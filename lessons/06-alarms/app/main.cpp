// Industrial 6: camera events as Modbus alarms.
//
// A camera knows things a plant wants in its alarm list: an input that
// opened, someone tampering with the view, a disk that failed, a network
// that went down. This app takes any events you choose on its settings page
// and serves them to a PLC or a SCADA system over Modbus TCP, as lesson 1
// served the camera's readings.
//
// Each chosen event gets the next address, from 0, in the order they were
// added. Event N has:
//   Discrete input N  (function 2)  its state: 1 while it is on. Always 0 for
//                                   an event that has no state, such as
//                                   tampering, which only happens.
//   Input register N  (function 4)  how many times it happened, or turned on,
//                                   since the app started. It counts up from
//                                   0 to 65535, then starts again at 0.
// A PLC that polls slowly never misses an event: it sees the count go up.
//
// Settings (on the app's settings page, or with cam.sh set):
//   Port    the TCP port to listen on, 1502 by default
//   Events  the chosen events, separated by ";". Each is four fields,
//           separated by "|": a name, the event's topic, a source filter and
//           the name of its state, such as
//             Virtual input 1|tns1:Device/tnsaxis:IO/VirtualInput|port:int=1|active
//           The source filter is key:type=value, or key:type= for any value,
//           or empty. An empty state means an event without a state.

#include <algorithm>
#include <array>
#include <axsdk/axevent.h>
#include <axsdk/axparameter.h>
#include <cstdint>
#include <cstdlib>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <syslog.h>
#include <vector>

// AXIS OS 11.11 doesn't have this function. Weak means it is null there;
// otherwise the app couldn't start.
#pragma weak ax_event_handler_unsubscribe_and_notify

#define APP_NAME "ind_alarms"
#define MAX_CLIENTS 4
#define IDLE_TIMEOUT_S 60
#define MAX_EVENTS 32

// Modbus exception codes: the answer when a request can't be served.
enum : uint8_t { ILLEGAL_FUNCTION = 1, ILLEGAL_ADDRESS = 2, ILLEGAL_VALUE = 3 };

// What the PLC reads: a state and a count for each event. The main loop
// writes them when an event arrives; the connection threads read them.
class Registers {
  public:
    struct Values {
        std::vector<bool> states;
        std::vector<uint16_t> counts;
    };

    Values get() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return values_;
    }
    void reset(size_t events) {
        std::lock_guard<std::mutex> lock(mutex_);
        values_.states.assign(events, false);
        values_.counts.assign(events, 0);
    }
    void set(size_t event, bool state, uint16_t count) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (event < values_.states.size()) {
            values_.states[event] = state;
            values_.counts[event] = count;
        }
    }

  private:
    mutable std::mutex mutex_;
    Values values_;
};

// One chosen event, parsed from the Events setting.
struct Alarm {
    size_t index = 0;  // its address
    std::string name;
    std::vector<std::pair<std::string, std::string>> topic;  // namespace and name, one per level
    std::string source_key, source_value;                    // source_value empty: any source
    AXEventValueType source_type = AX_VALUE_TYPE_STRING;
    std::string state_key;             // empty: the event has no state, it only happens
    std::map<std::string, bool> seen;  // each source's last state, such as port 1 and port 2
    uint16_t count     = 0;
    guint subscription = 0;
};

struct App {
    AXParameter* params     = nullptr;
    AXEventHandler* events  = nullptr;
    GSocketService* service = nullptr;
    int port                = 0;
    std::string events_setting;
    std::vector<std::unique_ptr<Alarm>> alarms;
    gint apply_pending = 0;
    Registers registers;
};

static std::vector<std::string> split(const std::string& s, char separator) {
    std::vector<std::string> parts;
    std::stringstream stream(s);
    std::string part;
    while (std::getline(stream, part, separator)) {
        parts.push_back(part);
    }
    return parts;
}

// ------------------------------------------------------------------ events

// "Virtual input 1|tns1:Device/tnsaxis:IO/VirtualInput|port:int=1|active"
// into an Alarm. A topic level without a namespace has its parent's, as in
// the camera's own list: VirtualInput is tnsaxis, like IO.
static bool parse_alarm(const std::string& entry, Alarm& alarm) {
    std::vector<std::string> fields = split(entry, '|');
    fields.resize(4);
    alarm.name = fields[0];
    std::string ns;
    for (const std::string& level : split(fields[1], '/')) {
        size_t colon = level.find(':');
        if (colon != std::string::npos) {
            ns = level.substr(0, colon);
        }
        std::string name = colon == std::string::npos ? level : level.substr(colon + 1);
        if (ns.empty() || name.empty()) {
            return false;
        }
        alarm.topic.emplace_back(ns, name);
    }
    if (alarm.topic.empty()) {
        return false;
    }
    if (!fields[2].empty()) {
        size_t colon = fields[2].find(':'), equals = fields[2].find('=');
        if (colon == std::string::npos || equals == std::string::npos || equals < colon) {
            return false;
        }
        alarm.source_key   = fields[2].substr(0, colon);
        std::string type   = fields[2].substr(colon + 1, equals - colon - 1);
        alarm.source_value = fields[2].substr(equals + 1);
        alarm.source_type  = type == "int"      ? AX_VALUE_TYPE_INT
                             : type == "bool"   ? AX_VALUE_TYPE_BOOL
                             : type == "double" ? AX_VALUE_TYPE_DOUBLE
                                                : AX_VALUE_TYPE_STRING;
    }
    alarm.state_key = fields[3];
    return true;
}

// The source of an event that arrived, as text, such as "1" for port 1.
static std::string source_of(const AXEventKeyValueSet* set, const Alarm& alarm) {
    if (alarm.source_key.empty()) {
        return "";
    }
    const char* key = alarm.source_key.c_str();
    switch (alarm.source_type) {
        case AX_VALUE_TYPE_INT: {
            gint value = 0;
            ax_event_key_value_set_get_integer(set, key, nullptr, &value, nullptr);
            return std::to_string(value);
        }
        case AX_VALUE_TYPE_BOOL: {
            gboolean value = FALSE;
            ax_event_key_value_set_get_boolean(set, key, nullptr, &value, nullptr);
            return value ? "1" : "0";
        }
        default: {
            gchar* value = nullptr;
            ax_event_key_value_set_get_string(set, key, nullptr, &value, nullptr);
            std::string text = value ? value : "";
            g_free(value);
            return text;
        }
    }
}

// An event arrived. axevent calls this on the main loop.
static void on_event(guint subscription, AXEvent* event, gpointer data) {
    App& app = *static_cast<App*>(data);
    // After a new Events setting, a last event from an old subscription can
    // still arrive. No alarm has that subscription anymore: skip it.
    auto found = std::find_if(app.alarms.begin(), app.alarms.end(),
                              [&](const auto& a) { return a->subscription == subscription; });
    if (found == app.alarms.end()) {
        ax_event_free(event);
        return;
    }
    Alarm& alarm                  = **found;
    const AXEventKeyValueSet* set = ax_event_get_key_value_set(event);
    std::string source            = source_of(set, alarm);
    std::string from              = source.empty() ? "" : " (" + alarm.source_key + " " + source + ")";

    if (alarm.state_key.empty()) {
        // No state: it happened. Count it.
        alarm.count++;
        syslog(LOG_INFO, "%s%s happened: count %u", alarm.name.c_str(), from.c_str(), alarm.count);
    } else {
        gboolean on = FALSE;
        gint number = 0;
        if (!ax_event_key_value_set_get_boolean(set, alarm.state_key.c_str(), nullptr, &on, nullptr) &&
            ax_event_key_value_set_get_integer(set, alarm.state_key.c_str(), nullptr, &number, nullptr)) {
            on = number != 0;
        }
        // The first report from a source is its state at the moment the app
        // subscribed, not a change: it isn't counted.
        auto before        = alarm.seen.find(source);
        bool first         = before == alarm.seen.end();
        bool was_on        = !first && before->second;
        alarm.seen[source] = on;
        if (on && !was_on && !first) {
            alarm.count++;
        }
        // Log changes, and a first report only when it's on: with any source,
        // every source reports at the start, such as 64 virtual inputs.
        if (first ? on : on != was_on) {
            syslog(LOG_INFO, "%s%s is %s: count %u", alarm.name.c_str(), from.c_str(), on ? "on" : "off", alarm.count);
        }
    }
    // With any source, the event is on while any of them is.
    bool on = std::any_of(alarm.seen.begin(), alarm.seen.end(), [](const auto& s) { return s.second; });
    app.registers.set(alarm.index, on, alarm.count);
    ax_event_free(event);
}

static void on_unsubscribed(guint, gpointer, GError* error) {
    if (error) {
        syslog(LOG_WARNING, "Could not unsubscribe: %s", error->message);
        g_error_free(error);
    }
}

struct OldSubscription {
    AXEventHandler* events;
    guint subscription;
};

static gpointer unsubscribe_thread(gpointer data) {
    auto* old     = static_cast<OldSubscription*>(data);
    GError* error = nullptr;
    ax_event_handler_unsubscribe(old->events, old->subscription, &error);
    on_unsubscribed(old->subscription, nullptr, error);
    delete old;
    return nullptr;
}

// Neither way waits here. The old function, the only one on AXIS OS 11.11,
// waits for the main loop: called on it, it blocks the app for 2 seconds per
// subscription. So it gets a short thread of its own.
static void unsubscribe(App& app, guint subscription) {
    if (ax_event_handler_unsubscribe_and_notify) {
        GError* error = nullptr;
        if (!ax_event_handler_unsubscribe_and_notify(app.events, subscription, on_unsubscribed, nullptr, &error)) {
            on_unsubscribed(subscription, nullptr, error);
        }
        return;
    }
    auto* old = new OldSubscription{app.events, subscription};
    g_thread_unref(g_thread_new("unsubscribe", unsubscribe_thread, old));
}

static void unsubscribe_all(App& app) {
    for (const auto& alarm : app.alarms) {
        if (alarm->subscription) {
            unsubscribe(app, alarm->subscription);
        }
    }
    app.alarms.clear();
}

static void subscribe(App& app, Alarm& alarm) {
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    for (size_t i = 0; i < alarm.topic.size(); i++) {
        std::string key = "topic" + std::to_string(i);
        ax_event_key_value_set_add_key_value(set, key.c_str(), alarm.topic[i].first.c_str(),
                                             alarm.topic[i].second.c_str(), AX_VALUE_TYPE_STRING, nullptr);
    }
    // Only one source, such as port 1, when the filter has a value.
    if (!alarm.source_key.empty() && !alarm.source_value.empty()) {
        const char* key   = alarm.source_key.c_str();
        const char* value = alarm.source_value.c_str();
        gint number       = atoi(value);
        gboolean flag     = alarm.source_value == "1" || alarm.source_value == "true";
        gdouble real      = g_ascii_strtod(value, nullptr);
        switch (alarm.source_type) {
            case AX_VALUE_TYPE_INT:
                ax_event_key_value_set_add_key_value(set, key, nullptr, &number, AX_VALUE_TYPE_INT, nullptr);
                break;
            case AX_VALUE_TYPE_BOOL:
                ax_event_key_value_set_add_key_value(set, key, nullptr, &flag, AX_VALUE_TYPE_BOOL, nullptr);
                break;
            case AX_VALUE_TYPE_DOUBLE:
                ax_event_key_value_set_add_key_value(set, key, nullptr, &real, AX_VALUE_TYPE_DOUBLE, nullptr);
                break;
            default:
                ax_event_key_value_set_add_key_value(set, key, nullptr, value, AX_VALUE_TYPE_STRING, nullptr);
        }
    }
    GError* error = nullptr;
    if (!ax_event_handler_subscribe(app.events, set, &alarm.subscription, on_event, &app, &error)) {
        syslog(LOG_WARNING, "Could not subscribe to %s: %s", alarm.name.c_str(), error->message);
        g_error_free(error);
        alarm.subscription = 0;
    }
    ax_event_key_value_set_free(set);
}

// Subscribe to the chosen events, each at the next address.
static void choose_events(App& app, const std::string& setting) {
    unsubscribe_all(app);
    for (const std::string& entry : split(setting, ';')) {
        if (entry.empty()) {
            continue;
        }
        auto alarm = std::make_unique<Alarm>();
        if (!parse_alarm(entry, *alarm)) {
            syslog(LOG_WARNING, "Skipping '%s': not name|topic|source|state", entry.c_str());
            continue;
        }
        if (app.alarms.size() == MAX_EVENTS) {
            syslog(LOG_WARNING, "Only the first %d events are served; skipping %s", MAX_EVENTS, alarm->name.c_str());
            continue;
        }
        alarm->index = app.alarms.size();
        app.alarms.push_back(std::move(alarm));
    }
    app.registers.reset(app.alarms.size());
    // The map a PLC programmer needs, in the log.
    for (const auto& alarm : app.alarms) {
        std::string source = alarm->source_key.empty()     ? ""
                             : alarm->source_value.empty() ? ", any " + alarm->source_key
                                                           : ", " + alarm->source_key + " " + alarm->source_value;
        syslog(LOG_INFO, "Address %zu: %s (%s%s)", alarm->index, alarm->name.c_str(),
               alarm->state_key.empty() ? "count only" : "state and count", source.c_str());
        subscribe(app, *alarm);
    }
    if (app.alarms.empty()) {
        syslog(LOG_WARNING, "No events chosen: choose some on the settings page");
    }
}

// ------------------------------------------------------------------ Modbus

static uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

static void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(value >> 8);
    out.push_back(value & 0xff);
}

// Answers one request: pdu is the function code and its data, without the
// 7-byte header. Returns the answer, also without the header. Only reading
// is allowed: alarms come from the camera.
static std::vector<uint8_t> answer(App& app, const std::vector<uint8_t>& pdu) {
    const uint8_t function = pdu[0];
    auto fail              = [&](uint8_t code) { return std::vector<uint8_t>{uint8_t(function | 0x80), code}; };
    if (function != 2 && function != 4) {
        return fail(ILLEGAL_FUNCTION);
    }
    if (pdu.size() != 5) {
        return fail(ILLEGAL_VALUE);
    }
    const auto regs      = app.registers.get();
    const unsigned start = get16(&pdu[1]), count = get16(&pdu[3]);
    if (count < 1 || count > (function == 2 ? 2000u : 125u)) {
        return fail(ILLEGAL_VALUE);
    }
    if (start + count > regs.counts.size()) {
        return fail(ILLEGAL_ADDRESS);
    }
    std::vector<uint8_t> out{function};
    if (function == 2) {
        // Bits, 8 to a byte, the first in the lowest bit.
        std::vector<uint8_t> bits((count + 7) / 8, 0);
        for (unsigned i = 0; i < count; i++) {
            if (regs.states[start + i]) {
                bits[i / 8] |= 1 << (i % 8);
            }
        }
        out.push_back(static_cast<uint8_t>(bits.size()));
        out.insert(out.end(), bits.begin(), bits.end());
    } else {
        out.push_back(static_cast<uint8_t>(count * 2));
        for (unsigned i = start; i < start + count; i++) {
            put16(out, regs.counts[i]);
        }
    }
    return out;
}

// One client, on its own thread, as in lesson 1.
static gboolean on_client(GThreadedSocketService*, GSocketConnection* connection, GObject*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_socket_set_timeout(g_socket_connection_get_socket(connection), IDLE_TIMEOUT_S);
    GInputStream* in   = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));

    std::string client      = "a client";
    GSocketAddress* address = g_socket_connection_get_remote_address(connection, nullptr);
    if (address) {
        gchar* ip = g_inet_address_to_string(g_inet_socket_address_get_address(G_INET_SOCKET_ADDRESS(address)));
        client    = ip;
        g_free(ip);
        g_object_unref(address);
    }
    syslog(LOG_INFO, "%s connected", client.c_str());

    std::array<uint8_t, 7> header;
    gsize got     = 0;
    GError* error = nullptr;
    while (g_input_stream_read_all(in, header.data(), header.size(), &got, nullptr, &error) && got == header.size()) {
        const uint16_t length = get16(&header[4]);
        if (get16(&header[2]) != 0 || length < 2 || length > 254) {
            syslog(LOG_WARNING, "%s sent something that isn't Modbus TCP; hanging up", client.c_str());
            break;
        }
        std::vector<uint8_t> pdu(length - 1);
        if (!g_input_stream_read_all(in, pdu.data(), pdu.size(), &got, nullptr, nullptr) || got != pdu.size()) {
            break;
        }
        const auto reply = answer(app, pdu);
        std::vector<uint8_t> frame{header[0], header[1], 0, 0};
        put16(frame, static_cast<uint16_t>(reply.size() + 1));
        frame.push_back(header[6]);
        frame.insert(frame.end(), reply.begin(), reply.end());
        if (!g_output_stream_write_all(out, frame.data(), frame.size(), nullptr, nullptr, nullptr)) {
            break;
        }
    }
    if (error && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT)) {
        syslog(LOG_INFO, "%s was silent for %d s; hanging up", client.c_str(), IDLE_TIMEOUT_S);
    } else {
        syslog(LOG_INFO, "%s disconnected", client.c_str());
    }
    g_clear_error(&error);
    return TRUE;
}

// ---------------------------------------------------------------- settings

static bool listen_on(App& app, int port) {
    if (app.service) {
        g_socket_service_stop(app.service);
        g_socket_listener_close(G_SOCKET_LISTENER(app.service));
        g_object_unref(app.service);
    }
    app.service   = g_threaded_socket_service_new(MAX_CLIENTS);
    GError* error = nullptr;
    if (!g_socket_listener_add_inet_port(G_SOCKET_LISTENER(app.service), port, nullptr, &error)) {
        syslog(LOG_ERR, "Could not listen on port %d: %s. Set Port to another number.", port, error->message);
        g_error_free(error);
        app.port = 0;
        return false;
    }
    g_signal_connect(app.service, "run", G_CALLBACK(on_client), &app);
    g_socket_service_start(app.service);
    app.port = port;
    syslog(LOG_INFO, "Modbus TCP server on port %d", port);
    return true;
}

static std::string read_text(App& app, const char* name, const char* fallback) {
    gchar* value = nullptr;
    std::string result(fallback);
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        result = value;
    }
    g_free(value);
    return result;
}

static gboolean apply_settings(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_atomic_int_set(&app.apply_pending, 0);
    std::string events = read_text(app, "Events", "");
    if (events != app.events_setting || app.alarms.empty()) {
        app.events_setting = events;
        choose_events(app, events);
    }
    int port = CLAMP(atoi(read_text(app, "Port", "1502").c_str()), 1024, 65535);
    if (port != app.port) {
        listen_on(app, port);
    }
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar*, const gchar*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    if (g_atomic_int_compare_and_exchange(&app.apply_pending, 0, 1)) {
        g_timeout_add(300, apply_settings, &app);
    }
}

static gboolean on_signal(gpointer loop) {
    g_main_loop_quit(static_cast<GMainLoop*>(loop));
    return G_SOURCE_REMOVE;
}

int main() {
    openlog(APP_NAME, LOG_PID, LOG_USER);
    App app;
    GError* error = nullptr;

    app.params = ax_parameter_new(APP_NAME, &error);
    if (!app.params) {
        syslog(LOG_ERR, "Could not open parameters: %s", error->message);
        return EXIT_FAILURE;
    }
    app.events = ax_event_handler_new();
    for (const char* name : {"Port", "Events"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    apply_settings(&app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    if (app.service) {
        g_socket_service_stop(app.service);
        g_socket_listener_close(G_SOCKET_LISTENER(app.service));
        g_object_unref(app.service);
    }
    // The event handler and its subscriptions are not cleaned up here: with the
    // main loop stopped, those calls wait until the camera kills the app, after
    // 15 seconds. The camera removes them when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
