// Industrial 1: the camera as a Modbus TCP server.
//
// A PLC or a SCADA system reads the camera like any other field device: it
// connects to the camera and asks for numbered registers. This app answers
// with the camera's temperature, CPU load and uptime, and takes one value the
// other way, a temperature limit. Above the limit, a discrete input and a
// camera event, "Too hot", switch on.
//
// The registers, numbered from 0 as they are on the wire:
//   Input registers (function 4, read only)
//     0  chip temperature in tenths of a degree: 523 is 52.3 °C
//     1  CPU load, the 1-minute average, in hundredths: 140 is 1.40
//     2  uptime in seconds, high 16 bits
//     3  uptime in seconds, low 16 bits
//   Holding registers (function 3 to read, 6 and 16 to write)
//     0  TooHotAbove, in whole °C; the same as the app's setting
//   Discrete inputs (function 2, read only)
//     0  too hot: the temperature is above TooHotAbove
//
// Settings (on the camera's settings page, or with cam.sh set):
//   Port         the TCP port to listen on, 1502 by default
//   TooHotAbove  the temperature limit in °C, 70 by default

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

#define APP_NAME "ind_modbus"
#define APP_LABEL "Industrial 1 Modbus server"
#define MAX_CLIENTS 4
#define IDLE_TIMEOUT_S 60

// Modbus exception codes: the answer when a request can't be served.
enum : uint8_t { ILLEGAL_FUNCTION = 1, ILLEGAL_ADDRESS = 2, ILLEGAL_VALUE = 3 };

// What the registers hold. The main loop writes the readings once a second,
// while the connection threads read them, and may write TooHotAbove. The mutex
// makes sure a client never sees half an update.
class Registers {
  public:
    struct Values {
        std::array<uint16_t, 4> input{};
        uint16_t too_hot_above = 70;
        bool too_hot           = false;
    };

    Values get() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return values_;
    }
    void set_readings(const std::array<uint16_t, 4>& input, bool too_hot) {
        std::lock_guard<std::mutex> lock(mutex_);
        values_.input   = input;
        values_.too_hot = too_hot;
    }
    void set_too_hot_above(uint16_t degrees) {
        std::lock_guard<std::mutex> lock(mutex_);
        values_.too_hot_above = degrees;
    }

  private:
    mutable std::mutex mutex_;
    Values values_;
};

struct App {
    AXParameter* params     = nullptr;
    AXEventHandler* events  = nullptr;
    GSocketService* service = nullptr;
    guint too_hot_event     = 0;
    bool too_hot            = false;  // the state last sent as an event
    int port                = 0;      // the port listened on now
    gint apply_pending      = 0;
    Registers registers;
};

// ---------------------------------------------------------------- readings

static double read_number(const char* path) {
    gchar* text = nullptr;
    double value = 0;
    if (g_file_get_contents(path, &text, nullptr, nullptr)) {
        value = g_ascii_strtod(text, nullptr);  // the first number in the file
    }
    g_free(text);
    return value;
}

static int read_setting(App& app, const char* name, int fallback) {
    gchar* value = nullptr;
    int number   = fallback;
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        number = atoi(value);
    }
    g_free(value);
    return number;
}

static void send_too_hot(App& app, bool active) {
    gboolean value          = active;
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "active", nullptr, &value, AX_VALUE_TYPE_BOOL, nullptr);
    AXEvent* event = ax_event_new2(set, nullptr);
    ax_event_handler_send_event(app.events, app.too_hot_event, event, nullptr);
    ax_event_free(event);
    ax_event_key_value_set_free(set);
}

// Once a second: read the camera, fill the input registers, and follow the
// limit with the discrete input and the event.
static gboolean on_tick(gpointer user_data) {
    App& app           = *static_cast<App*>(user_data);
    // Cameras without a chip temperature sensor read 0: never too hot.
    double temperature = read_number("/sys/class/thermal/thermal_zone0/temp") / 1000.0;
    double load        = read_number("/proc/loadavg");
    auto uptime        = static_cast<uint32_t>(read_number("/proc/uptime"));

    std::array<uint16_t, 4> input = {
        // TODO 1: Fill the four input registers, as in the register map at the top: the
        //    temperature in tenths of a degree, the load in hundredths, then the uptime's high 16
        //    bits and its low 16 bits. Round with + 0.5.
    };
    bool too_hot = temperature > app.registers.get().too_hot_above;
    app.registers.set_readings(input, too_hot);

    if (too_hot != app.too_hot) {
        app.too_hot = too_hot;
        send_too_hot(app, too_hot);
        syslog(LOG_INFO, "Too hot is now %s (%.1f °C)", too_hot ? "ON" : "OFF", temperature);
    }
    return G_SOURCE_CONTINUE;
}

// ------------------------------------------------------------------ Modbus

static uint16_t get16(const uint8_t* p) {
    // TODO 2: Return the 16-bit number at p. Modbus is big-endian: p[0] is the high byte, p[1] the
    //    low byte.
    return 0;
}

static void put16(std::vector<uint8_t>& out, uint16_t value) {
    // TODO 3: Append value to out as two bytes, high byte first.
}

// A write to TooHotAbove arrives on a connection thread. The settings belong
// to the main loop, so hand the value over and save it there.
static gboolean save_too_hot_above(gpointer data) {
    auto* change      = static_cast<std::pair<App*, std::string>*>(data);
    App& app          = *change->first;
    gchar* value      = g_strdup_printf("%u", app.registers.get().too_hot_above);
    if (!ax_parameter_set(app.params, "TooHotAbove", value, TRUE, nullptr)) {
        syslog(LOG_WARNING, "Could not save TooHotAbove");
    }
    syslog(LOG_INFO, "TooHotAbove set to %s °C by %s", value, change->second.c_str());
    g_free(value);
    delete change;
    return G_SOURCE_REMOVE;
}

// Answers one request: pdu is the function code and its data, without the
// 7-byte header. Returns the answer, also without the header.
static std::vector<uint8_t> answer(App& app, const std::vector<uint8_t>& pdu, const std::string& client) {
    const uint8_t function = pdu[0];
    auto fail              = [&](uint8_t code) { return std::vector<uint8_t>{uint8_t(function | 0x80), code}; };
    const auto regs        = app.registers.get();
    std::vector<uint8_t> out{function};

    switch (function) {
        case 2:    // read discrete inputs
        case 3:    // read holding registers
        case 4: {  // read input registers
            if (pdu.size() != 5) {
                return fail(ILLEGAL_VALUE);
            }
            const unsigned start = get16(&pdu[1]), count = get16(&pdu[3]);
            const unsigned size  = function == 2 ? 1 : function == 3 ? 1 : regs.input.size();
            if (count < 1 || count > (function == 2 ? 2000u : 125u)) {
                return fail(ILLEGAL_VALUE);
            }
            // TODO 4: Refuse a request that reaches past the last address (start + count more than
            //    size) with exception 2, ILLEGAL_ADDRESS.
            if (function == 2) {
                out.push_back(static_cast<uint8_t>((count + 7) / 8));  // bytes of bits that follow
                out.push_back(regs.too_hot ? 1 : 0);
            } else {
                out.push_back(static_cast<uint8_t>(count * 2));  // bytes that follow
                for (unsigned i = start; i < start + count; i++) {
                    put16(out, function == 3 ? regs.too_hot_above : regs.input[i]);
                }
            }
            return out;
        }
        case 6:     // write one holding register
        case 16: {  // write several holding registers
            unsigned start = 0, count = 1;
            uint16_t value = 0;
            if (function == 6 && pdu.size() == 5) {
                start = get16(&pdu[1]);
                value = get16(&pdu[3]);
            } else if (function == 16 && pdu.size() >= 6) {
                start = get16(&pdu[1]);
                count = get16(&pdu[3]);
                if (count < 1 || count > 123 || pdu[5] != count * 2u || pdu.size() != 6 + count * 2u) {
                    return fail(ILLEGAL_VALUE);
                }
                value = get16(&pdu[6]);
            } else {
                return fail(ILLEGAL_VALUE);
            }
            if (start + count > 1) {
                return fail(ILLEGAL_ADDRESS);
            }
            // TODO 5: Refuse a limit above 150 °C, the setting's range, with exception 3,
            //    ILLEGAL_VALUE.
            app.registers.set_too_hot_above(value);
            g_idle_add(save_too_hot_above, new std::pair<App*, std::string>(&app, client));
            // Function 6 echoes the request; function 16 confirms start and count.
            if (function == 6) {
                return pdu;
            }
            put16(out, start);
            put16(out, count);
            return out;
        }
        default:
            return fail(ILLEGAL_FUNCTION);
    }
}

// One client, on its own thread: read requests and answer them until it hangs
// up or stays silent for IDLE_TIMEOUT_S. Each request starts with the 7-byte
// MBAP header: transaction id, protocol id (0), length, unit id.
static gboolean on_client(GThreadedSocketService*, GSocketConnection* connection, GObject*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_socket_set_timeout(g_socket_connection_get_socket(connection), IDLE_TIMEOUT_S);
    GInputStream* in   = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(connection));

    std::string client = "a client";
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
    while (g_input_stream_read_all(in, header.data(), header.size(), &got, nullptr, &error) &&
           got == header.size()) {
        const uint16_t length = get16(&header[4]);  // the unit id and the request after it
        if (get16(&header[2]) != 0 || length < 2 || length > 254) {
            syslog(LOG_WARNING, "%s sent something that isn't Modbus TCP; hanging up", client.c_str());
            break;
        }
        std::vector<uint8_t> pdu(length - 1);
        if (!g_input_stream_read_all(in, pdu.data(), pdu.size(), &got, nullptr, nullptr) || got != pdu.size()) {
            break;
        }
        const auto reply = answer(app, pdu, client);
        // The same transaction id and unit id, so the client can match them up.
        // TODO 6: Start the answer with its 7-byte header: the request's transaction id (header[0]
        //    and header[1]), the protocol id 0 (two bytes), the length of what follows (the unit
        //    id and the reply) with put16(), and the unit id, header[6].
        std::vector<uint8_t> frame;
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
        // Usually something else on the device already uses the port. The app
        // keeps running, so a new Port in the settings fixes it without a reinstall.
        syslog(LOG_ERR, "Could not listen on port %d: %s. Set Port to another number.", port, error->message);
        g_error_free(error);
        app.port = 0;  // so setting any port, even the old one, tries again
        return false;
    }
    g_signal_connect(app.service, "run", G_CALLBACK(on_client), &app);
    g_socket_service_start(app.service);
    app.port = port;
    syslog(LOG_INFO, "Modbus TCP server on port %d", port);
    return true;
}

static gboolean apply_settings(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_atomic_int_set(&app.apply_pending, 0);
    app.registers.set_too_hot_above(static_cast<uint16_t>(CLAMP(read_setting(app, "TooHotAbove", 70), 0, 150)));
    int port = CLAMP(read_setting(app, "Port", 1502), 1024, 65535);
    if (port != app.port) {
        listen_on(app, port);
    }
    syslog(LOG_INFO, "Too hot above %u °C", app.registers.get().too_hot_above);
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar*, const gchar*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    // Several settings can change at once; apply them together, once (Foundations 2).
    if (g_atomic_int_compare_and_exchange(&app.apply_pending, 0, 1)) {
        g_timeout_add(300, apply_settings, &app);
    }
}

static void declare_too_hot(App& app) {
    gboolean off            = FALSE;
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "topic0", "tnsaxis", "CameraApplicationPlatform", AX_VALUE_TYPE_STRING,
                                         nullptr);
    ax_event_key_value_set_add_key_value(set, "topic1", "tnsaxis", APP_NAME, AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_nice_names(set, "topic1", "tnsaxis", APP_NAME, APP_LABEL, nullptr);
    ax_event_key_value_set_add_key_value(set, "topic2", "tnsaxis", "TooHot", AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_nice_names(set, "topic2", "tnsaxis", "TooHot", "Too hot", nullptr);
    ax_event_key_value_set_add_key_value(set, "active", nullptr, &off, AX_VALUE_TYPE_BOOL, nullptr);
    ax_event_key_value_set_mark_as_data(set, "active", nullptr, nullptr);
    GError* error = nullptr;
    if (!ax_event_handler_declare(app.events, set, FALSE, &app.too_hot_event, nullptr, nullptr, &error)) {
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
    declare_too_hot(app);
    for (const char* name : {"Port", "TooHotAbove"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }

    apply_settings(&app);
    // The event's first state, once the declaration is in place (Foundations 3).
    g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
        App& app = *static_cast<App*>(data);
        send_too_hot(app, app.too_hot);
        return G_SOURCE_REMOVE;
    }, &app);
    on_tick(&app);
    g_timeout_add_seconds(1, on_tick, &app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    g_socket_service_stop(app.service);
    g_socket_listener_close(G_SOCKET_LISTENER(app.service));
    g_object_unref(app.service);
    // The events are not undeclared here, nor the handler freed: with the main
    // loop stopped, those calls wait 2 seconds for each event. The camera
    // removes the events when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
