// Industrial 2: the camera reads a PLC over Modbus TCP.
//
// A plant's values live in its PLCs: tank levels, pressures, counts, alarms.
// This app asks a PLC for one holding register every PollSeconds, as a SCADA
// system does, and turns it into a camera event: "Value high" is on while the
// value is above HighAbove. Camera rules can then record, switch an output or
// put text on the video.
//
// Settings (on the camera's settings page, or with cam.sh set):
//   PlcAddress   the PLC's IP address or host name
//   PlcPort      its Modbus TCP port: 502 for a real PLC, 5020 for plant.sh plc
//   UnitId       the unit ID, 1 for most PLCs
//   Register     the holding register to read, from 0
//   HighAbove    the limit, in the register's own units
//   PollSeconds  how often to ask, 1 to 60

#include <array>
#include <axsdk/axevent.h>
#include <axsdk/axparameter.h>
#include <cstdint>
#include <cstdlib>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <mutex>
#include <string>
#include <syslog.h>
#include <vector>

#define APP_NAME "ind_plc"
#define APP_LABEL "Industrial 2 Modbus client"
#define TIMEOUT_S 5
#define RETRY_S 5

// What the app asks for. The main loop sets it from the settings; the polling
// thread reads it, and reconnects when the PLC's address changed.
struct Config {
    std::string address;
    int port         = 502;
    int unit         = 1;
    int reg          = 0;
    int poll_seconds = 1;
};

class SharedConfig {
  public:
    // Returns the config and how many times it changed, so the thread can
    // tell a new one from the one it already uses.
    Config get(unsigned& changes) const {
        std::lock_guard<std::mutex> lock(mutex_);
        changes = changes_;
        return config_;
    }
    void set(const Config& config) {
        std::lock_guard<std::mutex> lock(mutex_);
        config_ = config;
        changes_++;
    }

  private:
    mutable std::mutex mutex_;
    Config config_;
    unsigned changes_ = 0;
};

struct App {
    AXParameter* params    = nullptr;
    AXEventHandler* events = nullptr;
    guint high_event       = 0;
    bool high              = false;  // the state last sent as an event
    int high_above         = 80;     // main loop only
    bool have_value        = false;
    gint apply_pending     = 0;
    gint stopping          = 0;
    std::string last_problem;  // so the same problem is logged once, not every 5 s
    SharedConfig config;
};

// ---------------------------------------------------- results, on the main loop

// What the polling thread found. It hands each result to the main loop with
// g_idle_add(): settings, events and the app's state belong to the main loop.
struct Result {
    App* app;
    bool ok;
    int value;
    std::string text;  // what went wrong, or that the connection is up
};

static void send_high(App& app, bool active) {
    gboolean value          = active;
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "active", nullptr, &value, AX_VALUE_TYPE_BOOL, nullptr);
    AXEvent* event = ax_event_new2(set, nullptr);
    ax_event_handler_send_event(app.events, app.high_event, event, nullptr);
    ax_event_free(event);
    ax_event_key_value_set_free(set);
}

static gboolean on_result(gpointer data) {
    Result* result = static_cast<Result*>(data);
    App& app       = *result->app;
    if (!result->ok) {
        if (result->text != app.last_problem) {
            syslog(LOG_WARNING, "%s", result->text.c_str());
            app.last_problem = result->text;
        }
        app.have_value = false;
    } else if (!result->text.empty()) {
        syslog(LOG_INFO, "%s", result->text.c_str());  // connected
        app.last_problem.clear();
    } else {
        bool high = result->value > app.high_above;
        app.last_problem.clear();
        if (!app.have_value) {
            syslog(LOG_INFO, "Read %d", result->value);
            app.have_value = true;
        }
        if (high != app.high) {
            app.high = high;
            send_high(app, high);
            syslog(LOG_INFO, "Value high is now %s (%d, limit %d)", high ? "ON" : "OFF", result->value,
                   app.high_above);
        }
    }
    delete result;
    return G_SOURCE_REMOVE;
}

static void hand_over(App& app, bool ok, int value, const std::string& text) {
    g_idle_add(on_result, new Result{&app, ok, value, text});
}

// ------------------------------------------------- Modbus, on the polling thread

static uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

static void put16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(value >> 8);
    out.push_back(value & 0xff);
}

static const char* exception_name(int code) {
    switch (code) {
        case 1:
            return "illegal function";
        case 2:
            return "illegal data address";
        case 3:
            return "illegal data value";
        case 4:
            return "server device failure";
        case 10:
            return "gateway path unavailable";
        case 11:
            return "gateway target device failed to respond";
        default:
            return "unknown exception";
    }
}

// Asks for one holding register (function 3). Returns false if the connection
// failed, with the reason in problem. A PLC's exception is an answer, not a
// connection failure: it returns true with problem set.
static bool read_register(GSocketConnection* connection, const Config& config, uint16_t transaction, int& value,
                          std::string& problem) {
    std::vector<uint8_t> request;
    put16(request, transaction);
    put16(request, 0);  // protocol: Modbus
    put16(request, 6);  // 6 bytes follow
    request.push_back(static_cast<uint8_t>(config.unit));
    request.push_back(3);  // read holding registers
    put16(request, static_cast<uint16_t>(config.reg));
    put16(request, 1);  // one register

    GError* error      = nullptr;
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
    GInputStream* in   = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    std::array<uint8_t, 7> header;
    gsize got = 0;
    if (!g_output_stream_write_all(out, request.data(), request.size(), nullptr, nullptr, &error) ||
        !g_input_stream_read_all(in, header.data(), header.size(), &got, nullptr, &error) || got != header.size()) {
        problem = error ? error->message : "the PLC closed the connection";
        g_clear_error(&error);
        return false;
    }
    const uint16_t length = get16(&header[4]);
    if (get16(&header[0]) != transaction || get16(&header[2]) != 0 || length < 3 || length > 254) {
        problem = "the PLC's answer isn't Modbus TCP";
        return false;
    }
    std::vector<uint8_t> pdu(length - 1);
    if (!g_input_stream_read_all(in, pdu.data(), pdu.size(), &got, nullptr, &error) || got != pdu.size()) {
        problem = error ? error->message : "the PLC closed the connection";
        g_clear_error(&error);
        return false;
    }
    if (pdu[0] == (3 | 0x80)) {  // an exception: the PLC said no, and why
        problem = std::string("The PLC refused to read register ") + std::to_string(config.reg) + ": exception " +
                  std::to_string(pdu[1]) + ", " + exception_name(pdu[1]);
        return true;
    }
    if (pdu[0] != 3 || pdu.size() != 4 || pdu[1] != 2) {
        problem = "the PLC's answer isn't the one register asked for";
        return false;
    }
    value = get16(&pdu[2]);
    return true;
}

// Sleeps for seconds, but wakes early when the app stops or the config changes.
static void wait(App& app, int seconds, unsigned changes) {
    for (int i = 0; i < seconds * 10 && !g_atomic_int_get(&app.stopping); i++) {
        unsigned now = 0;
        app.config.get(now);
        if (now != changes) {
            return;
        }
        g_usleep(G_USEC_PER_SEC / 10);
    }
}

// The polling thread: connect, ask, hand over the answer, wait, repeat. It may
// block on the network, which the main loop must never do.
static gpointer poll_plc(gpointer data) {
    App& app                      = *static_cast<App*>(data);
    GSocketClient* client         = g_socket_client_new();
    g_socket_client_set_timeout(client, TIMEOUT_S);
    GSocketConnection* connection = nullptr;
    unsigned connected_changes    = 0;
    uint16_t transaction          = 0;

    while (!g_atomic_int_get(&app.stopping)) {
        unsigned changes = 0;
        Config config    = app.config.get(changes);
        if (connection && changes != connected_changes) {
            g_clear_object(&connection);  // the settings changed: connect again
        }
        if (config.address.empty()) {
            hand_over(app, false, 0, "Set PlcAddress to the PLC's address");
            wait(app, RETRY_S, changes);
            continue;
        }
        if (!connection) {
            GError* error = nullptr;
            connection    = g_socket_client_connect_to_host(client, config.address.c_str(), config.port, nullptr, &error);
            if (!connection) {
                hand_over(app, false, 0,
                          "Can't reach the PLC at " + config.address + ":" + std::to_string(config.port) + ": " +
                              error->message + "; trying again every " + std::to_string(RETRY_S) + " s");
                g_clear_error(&error);
                wait(app, RETRY_S, changes);
                continue;
            }
            connected_changes = changes;
            hand_over(app, true, 0, "Connected to the PLC at " + config.address + ":" + std::to_string(config.port));
        }
        int value = 0;
        std::string problem;
        if (!read_register(connection, config, ++transaction, value, problem)) {
            hand_over(app, false, 0, "Lost the PLC: " + problem);
            g_clear_object(&connection);
            wait(app, RETRY_S, changes);
            continue;
        }
        hand_over(app, problem.empty(), value, problem);
        wait(app, config.poll_seconds, changes);
    }
    g_clear_object(&connection);
    g_object_unref(client);
    return nullptr;
}

// ------------------------------------------------------- settings, main loop

static int read_number(App& app, const char* name, int fallback) {
    gchar* value = nullptr;
    int number   = fallback;
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        number = atoi(value);
    }
    g_free(value);
    return number;
}

static gboolean apply_settings(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_atomic_int_set(&app.apply_pending, 0);
    Config config;
    gchar* address = nullptr;
    if (ax_parameter_get(app.params, "PlcAddress", &address, nullptr)) {
        config.address = g_strstrip(address);
    }
    g_free(address);
    config.port         = CLAMP(read_number(app, "PlcPort", 502), 1, 65535);
    config.unit         = CLAMP(read_number(app, "UnitId", 1), 0, 255);
    config.reg          = CLAMP(read_number(app, "Register", 0), 0, 65535);
    config.poll_seconds = CLAMP(read_number(app, "PollSeconds", 1), 1, 60);
    app.high_above      = CLAMP(read_number(app, "HighAbove", 80), 0, 65535);
    app.have_value      = false;  // log the next value, read with the new settings
    app.config.set(config);
    syslog(LOG_INFO, "PLC %s:%d, unit %d, register %d every %d s; Value high above %d",
           config.address.empty() ? "(not set)" : config.address.c_str(), config.port, config.unit, config.reg,
           config.poll_seconds, app.high_above);
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar*, const gchar*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    // Several settings can change at once; apply them together, once (Foundations 2).
    if (g_atomic_int_compare_and_exchange(&app.apply_pending, 0, 1)) {
        g_timeout_add(300, apply_settings, &app);
    }
}

static void declare_high(App& app) {
    gboolean off            = FALSE;
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "topic0", "tnsaxis", "CameraApplicationPlatform", AX_VALUE_TYPE_STRING,
                                         nullptr);
    ax_event_key_value_set_add_key_value(set, "topic1", "tnsaxis", APP_NAME, AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_nice_names(set, "topic1", "tnsaxis", APP_NAME, APP_LABEL, nullptr);
    ax_event_key_value_set_add_key_value(set, "topic2", "tnsaxis", "ValueHigh", AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_nice_names(set, "topic2", "tnsaxis", "ValueHigh", "Value high", nullptr);
    ax_event_key_value_set_add_key_value(set, "active", nullptr, &off, AX_VALUE_TYPE_BOOL, nullptr);
    ax_event_key_value_set_mark_as_data(set, "active", nullptr, nullptr);
    GError* error = nullptr;
    if (!ax_event_handler_declare(app.events, set, FALSE, &app.high_event, nullptr, nullptr, &error)) {
        syslog(LOG_ERR, "Could not declare the event: %s", error->message);
        exit(EXIT_FAILURE);
    }
    ax_event_key_value_set_free(set);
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
    declare_high(app);
    for (const char* name : {"PlcAddress", "PlcPort", "UnitId", "Register", "HighAbove", "PollSeconds"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    apply_settings(&app);

    // The event's first state, once the declaration is in place (Foundations 3).
    g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
        App& app = *static_cast<App*>(data);
        send_high(app, app.high);
        return G_SOURCE_REMOVE;
    }, &app);
    GThread* poller = g_thread_new("poll", poll_plc, &app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    g_atomic_int_set(&app.stopping, 1);
    g_thread_join(poller);
    // The events are not undeclared here, nor the handler freed: with the main
    // loop stopped, those calls wait 2 seconds for each event. The camera
    // removes the events when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
