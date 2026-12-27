// Industrial 8: the camera shows PLC values on the video.
//
// This app reads up to four holding registers from a PLC over Modbus TCP, in
// one request every PollSeconds, turns them into one line of text, and puts
// the line on the video: it sends the text to a text overlay that contains a
// dynamic text modifier, #D1 by default, with the camera's dynamic text API.
// When the PLC goes away, the overlay shows OfflineText.
//
// The overlay call is DOCUMENTED BUT NOT YET DEVICE-TESTED on AXIS OS 11.11
// and 12.x. The Axis documentation, "Dynamic text" in the Overlay API:
//   https://developer.axis.com/vapix/network-video/overlay-api/
// says (GET only, security level Operator):
//   GET /axis-cgi/dynamicoverlay.cgi?action=settext&text=<string>&text_index=<1..16>[&camera=<n>]
// and that text_index=3&text=Hello maps "Hello" to the modifier #D3. The
// documentation lists no answer body for settext. Cameras answer some
// refusals with HTTP 200 and {"error": ...}, so the app checks for both. The
// app doesn't create the overlay: an operator makes a text overlay that
// contains #D1 (see the lesson).
//
// Settings (on the camera's settings page, or with cam.sh set):
//   PlcAddress     the PLC's IP address or host name
//   PlcPort        its Modbus TCP port: 502 for a real PLC, 5020 for plant.sh plc
//   UnitId         the unit ID, 1 for most PLCs
//   FirstRegister  the first holding register to read, from 0
//   PollSeconds    how often to ask, 1 to 60
//   OverlayText    the text, with {1} to {4} for the values (see format.h)
//   Scale1 to 4    each value is divided by this: 10 turns 253 into 25.3
//   OfflineText    the text while the PLC can't be read
//   TextIndex      which dynamic text, 1 to 16: #D1 to #D16
//   Channel        the video channel of the overlay, 1 for most cameras
//
// The app only reads from the PLC. It never writes to it.

#include <array>
#include <axsdk/axparameter.h>
#include <cstdint>
#include <cstdlib>
#include <curl/curl.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <mutex>
#include <string>
#include <syslog.h>
#include <vector>

#include "format.h"

#define APP_NAME "ind_overlay"
#define TIMEOUT_S 5
#define RETRY_S 5
#define OVERLAY_URL "http://127.0.0.12/axis-cgi/dynamicoverlay.cgi"
#define VAPIX_ACCOUNT "ind-overlay"
#define OVERLAY_MAX 512  // the documented limit for one text overlay, in characters

// What the app does. The main loop sets it from the settings; the polling
// thread reads it, and starts again when it changes.
struct Config {
    std::string address;
    int port         = 502;
    int unit         = 1;
    int first_reg    = 0;
    int poll_seconds = 1;
    std::string format;
    std::string offline_text;
    int scales[MAX_VALUES] = {1, 10, 1, 1};
    int text_index         = 1;
    int channel            = 1;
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
    AXParameter* params = nullptr;
    gint apply_pending  = 0;
    gint stopping       = 0;
    // So the same problem is logged once, not every 5 s: one for the PLC, one for the overlay.
    std::string last_plc_problem;
    std::string last_overlay_problem;
    SharedConfig config;
};

// ---------------------------------------------------- log lines, on the main loop

// What the polling thread has to say. It hands each message to the main loop
// with g_idle_add(): the log's "once" bookkeeping belongs to the main loop.
struct Message {
    App* app;
    bool overlay;  // about the overlay call (true) or the PLC (false)
    bool ok;       // false: a problem, logged once until it clears
    std::string text;
};

static gboolean on_message(gpointer data) {
    Message* message = static_cast<Message*>(data);
    App& app         = *message->app;
    std::string& last = message->overlay ? app.last_overlay_problem : app.last_plc_problem;
    if (!message->ok) {
        if (message->text != last) {
            syslog(LOG_WARNING, "%s", message->text.c_str());
            last = message->text;
        }
    } else {
        syslog(LOG_INFO, "%s", message->text.c_str());
        last.clear();
    }
    delete message;
    return G_SOURCE_REMOVE;
}

static void tell(App& app, bool overlay, bool ok, const std::string& text) {
    g_idle_add(on_message, new Message{&app, overlay, ok, text});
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

// Asks for count holding registers in one request (function 3). Returns false
// if the connection failed, with the reason in problem. A PLC's exception is
// an answer, not a connection failure: it returns true with problem set.
static bool read_registers(GSocketConnection* connection, const Config& config, uint16_t transaction, int count,
                           uint16_t* values, std::string& problem) {
    std::vector<uint8_t> request;
    put16(request, transaction);
    put16(request, 0);  // protocol: Modbus
    put16(request, 6);  // 6 bytes follow
    request.push_back(static_cast<uint8_t>(config.unit));
    request.push_back(3);  // read holding registers
    put16(request, static_cast<uint16_t>(config.first_reg));
    put16(request, static_cast<uint16_t>(count));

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
        problem = std::string("The PLC refused to read ") + std::to_string(count) + " register(s) from " +
                  std::to_string(config.first_reg) + ": exception " + std::to_string(pdu[1]) + ", " +
                  exception_name(pdu[1]);
        return true;
    }
    if (pdu[0] != 3 || pdu.size() != static_cast<size_t>(2 + 2 * count) || pdu[1] != 2 * count) {
        problem = "the PLC's answer isn't the registers asked for";
        return false;
    }
    for (int i = 0; i < count; i++) {
        values[i] = get16(&pdu[2 + 2 * i]);
    }
    return true;
}

// ------------------------------------------------- the overlay, on the polling thread

// The overlay call is HTTP to the camera itself, with the app's own VAPIX
// service account. The camera makes the account for the name we ask for;
// the answer is "user:password", which must never be logged.
static gchar* get_vapix_credentials(std::string& problem) {
    GError* error        = nullptr;
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
    if (!bus) {
        problem = std::string("Could not connect to D-Bus: ") + error->message;
        g_clear_error(&error);
        return nullptr;
    }
    GVariant* result = g_dbus_connection_call_sync(
        bus, "com.axis.HTTPConf1", "/com/axis/HTTPConf1/VAPIXServiceAccounts1",
        "com.axis.HTTPConf1.VAPIXServiceAccounts1", "GetCredentials", g_variant_new("(s)", VAPIX_ACCOUNT),
        G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
    g_object_unref(bus);
    if (!result) {
        problem = std::string("Could not get a VAPIX account '") + VAPIX_ACCOUNT + "': " + error->message;
        g_clear_error(&error);
        return nullptr;
    }
    gchar* credentials = nullptr;
    g_variant_get(result, "(s)", &credentials);
    g_variant_unref(result);
    return credentials;
}

// Keeps the first part of the camera's answer, for the log if something is wrong.
static size_t on_body(char* data, size_t size, size_t count, void* body) {
    std::string& text = *static_cast<std::string*>(body);
    if (text.size() < 200) {
        text.append(data, size * count);
    }
    return size * count;
}

class Overlay {
  public:
    ~Overlay() {
        if (curl_) {
            curl_easy_cleanup(curl_);
        }
        g_free(credentials_);
    }

    // Sets dynamic text number text_index to text, with the documented call.
    // Returns false with the reason in problem if it didn't work.
    bool set_text(const std::string& text, int text_index, int channel, std::string& problem) {
        if (!credentials_) {
            credentials_ = get_vapix_credentials(problem);
            if (!credentials_) {
                return false;
            }
        }
        if (!curl_) {
            curl_ = curl_easy_init();
            if (!curl_) {
                problem = "Could not set up libcurl";
                return false;
            }
        }
        char* escaped = curl_easy_escape(curl_, text.c_str(), static_cast<int>(text.size()));
        if (!escaped) {
            problem = "Could not escape the text";
            return false;
        }
        std::string url = std::string(OVERLAY_URL) + "?action=settext&text_index=" + std::to_string(text_index) +
                          "&camera=" + std::to_string(channel) + "&text=" + escaped;
        curl_free(escaped);

        std::string body;
        long http = 0;
        CURLcode res = curl_easy_setopt(curl_, CURLOPT_URL, url.c_str());
        // The call goes to the camera itself, on 127.0.0.12, with the app's own account.
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_USERPWD, credentials_);
        }
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_HTTPAUTH, static_cast<long>(CURLAUTH_BASIC));
        }
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, on_body);
        }
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &body);
        }
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_TIMEOUT, static_cast<long>(TIMEOUT_S));
        }
        if (res == CURLE_OK) {
            res = curl_easy_setopt(curl_, CURLOPT_NOSIGNAL, 1L);  // required when threads use libcurl
        }
        if (res == CURLE_OK) {
            res = curl_easy_perform(curl_);
        }
        if (res == CURLE_OK) {
            res = curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &http);
        }
        if (res != CURLE_OK) {
            problem = std::string("The overlay call failed: ") + curl_easy_strerror(res);
            return false;
        }
        if (http != 200) {
            problem = "The camera refused the overlay call: HTTP " + std::to_string(http);
            if (!body.empty()) {
                problem += ", " + body.substr(0, 100);
            }
            return false;
        }
        // Some refusals come with HTTP 200, and {"error": ...} as the answer.
        if (body.rfind("{\"error\"", 0) == 0) {
            problem = "The camera refused the overlay text: " + body.substr(0, 100);
            return false;
        }
        return true;
    }

  private:
    CURL* curl_        = nullptr;
    gchar* credentials_ = nullptr;
};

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

// The text the overlay would show, cut to the documented limit.
static std::string limit_text(std::string text) {
    if (text.size() > OVERLAY_MAX) {
        const gchar* end = nullptr;
        g_utf8_validate(text.c_str(), OVERLAY_MAX, &end);
        text.resize(end - text.c_str());
    }
    return text;
}

// Sends the text if it isn't the one on the video already. A failed call is
// not remembered as sent, so the next poll tries again.
static void show(App& app, Overlay& overlay, const Config& config, const std::string& wanted, const char* what,
                 std::string& shown, bool& logged) {
    const std::string text = limit_text(wanted);
    if (text == shown && logged) {
        return;
    }
    std::string problem;
    if (!overlay.set_text(text, config.text_index, config.channel, problem)) {
        shown.clear();
        logged = false;
        tell(app, true, false, problem);
        return;
    }
    shown = text;
    if (!logged) {  // the first call that works, and the first after a change of state
        logged = true;
        tell(app, true, true,
             std::string("Overlay text #D") + std::to_string(config.text_index) + " set (" + what + "): " + text);
    }
}

// The polling thread: connect, ask, show, wait, repeat. It may block on the
// network, which the main loop must never do.
static gpointer poll_plc(gpointer data) {
    App& app                      = *static_cast<App*>(data);
    GSocketClient* client         = g_socket_client_new();
    g_socket_client_set_timeout(client, TIMEOUT_S);
    GSocketConnection* connection = nullptr;
    Overlay overlay;
    unsigned connected_changes = 0;
    uint16_t transaction       = 0;
    std::string shown;       // the text the overlay has now
    bool logged     = false;  // whether the current kind of text (values or offline) has been logged
    bool had_values = false;  // for the overlay's log line: values or offline text
    bool read_logged = false;

    while (!g_atomic_int_get(&app.stopping)) {
        unsigned changes = 0;
        Config config    = app.config.get(changes);
        if (changes != connected_changes) {  // the settings changed: connect and send the text again
            g_clear_object(&connection);
            shown.clear();
            logged      = false;
            read_logged = false;
            connected_changes = changes;
        }
        if (config.address.empty()) {
            tell(app, false, false, "Set PlcAddress to the PLC's address");
            wait(app, RETRY_S, changes);
            continue;
        }
        const int count = CLAMP(highest_placeholder(config.format), 1, MAX_VALUES);
        std::string problem;
        bool got_values = false;
        uint16_t values[MAX_VALUES] = {0};

        if (!connection) {
            GError* error = nullptr;
            connection    = g_socket_client_connect_to_host(client, config.address.c_str(), config.port, nullptr, &error);
            if (!connection) {
                tell(app, false, false,
                     "Can't reach the PLC at " + config.address + ":" + std::to_string(config.port) + ": " +
                         error->message + "; trying again every " + std::to_string(RETRY_S) + " s");
                g_clear_error(&error);
            } else {
                tell(app, false, true,
                     "Connected to the PLC at " + config.address + ":" + std::to_string(config.port));
            }
        }
        if (connection) {
            if (!read_registers(connection, config, ++transaction, count, values, problem)) {
                tell(app, false, false, "Lost the PLC: " + problem);
                g_clear_object(&connection);
            } else if (!problem.empty()) {
                tell(app, false, false, problem);  // a refusal: the connection is fine
            } else {
                got_values = true;
            }
        }

        if (got_values) {
            if (!read_logged) {
                read_logged = true;
                std::string line = "Read " + std::to_string(count) + " register(s) from " +
                                   std::to_string(config.first_reg) + ":";
                for (int i = 0; i < count; i++) {
                    line += " " + std::to_string(values[i]);
                }
                tell(app, false, true, line);
            }
            if (!had_values) {  // the PLC is back: log the next overlay call
                logged     = false;
                had_values = true;
            }
            show(app, overlay, config, format_text(config.format, values, count, config.scales), "values", shown,
                 logged);
            wait(app, config.poll_seconds, changes);
        } else {
            if (had_values) {  // the PLC just went: log the offline text
                logged     = false;
                had_values = false;
            }
            show(app, overlay, config, config.offline_text, "PLC offline", shown, logged);
            read_logged = false;
            wait(app, connection ? config.poll_seconds : RETRY_S, changes);
        }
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

static std::string read_text(App& app, const char* name, const char* fallback) {
    gchar* value = nullptr;
    std::string text = fallback;
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        text = value;
    }
    g_free(value);
    return text;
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
    config.first_reg    = CLAMP(read_number(app, "FirstRegister", 0), 0, 65535);
    config.poll_seconds = CLAMP(read_number(app, "PollSeconds", 1), 1, 60);
    config.format       = read_text(app, "OverlayText", "Tank {1} pct  Temp {2} C  Flow {3}");
    config.offline_text = read_text(app, "OfflineText", "PLC offline");
    for (int i = 0; i < MAX_VALUES; i++) {
        const std::string name = "Scale" + std::to_string(i + 1);
        config.scales[i]       = CLAMP(read_number(app, name.c_str(), i == 1 ? 10 : 1), 1, 1000);
    }
    config.text_index = CLAMP(read_number(app, "TextIndex", 1), 1, 16);
    config.channel    = CLAMP(read_number(app, "Channel", 1), 1, 16);
    app.config.set(config);
    syslog(LOG_INFO, "PLC %s:%d, unit %d, registers from %d every %d s; text #D%d on channel %d",
           config.address.empty() ? "(not set)" : config.address.c_str(), config.port, config.unit, config.first_reg,
           config.poll_seconds, config.text_index, config.channel);
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar*, const gchar*, gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    // Several settings can change at once; apply them together, once (Foundations 2).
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
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        syslog(LOG_ERR, "Could not start libcurl");
        return EXIT_FAILURE;
    }
    for (const char* name : {"PlcAddress", "PlcPort", "UnitId", "FirstRegister", "PollSeconds", "OverlayText",
                             "Scale1", "Scale2", "Scale3", "Scale4", "OfflineText", "TextIndex", "Channel"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    apply_settings(&app);
    GThread* poller = g_thread_new("poll", poll_plc, &app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    g_atomic_int_set(&app.stopping, 1);
    g_thread_join(poller);
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    curl_global_cleanup();
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
