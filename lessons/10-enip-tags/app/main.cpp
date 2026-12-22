// Industrial 10: the camera reads tags from a ControlLogix PLC over EtherNet/IP.
//
// A Rockwell ControlLogix PLC keeps its values in named tags: Tank_Level,
// Temp, Pump. A SCADA system, or this app, asks for a tag by name, and the PLC
// answers with the value and its data type. The protocol underneath, CIP over
// EtherNet/IP, is big, so the libplctag library speaks it for us.
//
// This app reads the tags named in the Tags setting every PollSeconds, and
// logs the values whenever one changes. It only reads: it never writes a tag.
//
// Settings (on the camera's settings page, or with cam.sh set):
//   PlcAddress   the PLC's IP address or host name
//   PlcPort      its EtherNet/IP port: 44818 for a real PLC and for plant.sh enip
//   Path         the route to the PLC's CPU: 1,0 is slot 0 of the rack the network card is in
//   Tags         NAME:TYPE, separated by ;. TYPE is DINT, REAL or BOOL
//   PollSeconds  how often to ask, 1 to 60

#include <axsdk/axparameter.h>
#include <cstdint>
#include <cstdlib>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <libplctag.h>
#include <mutex>
#include <string>
#include <syslog.h>
#include <vector>

#define APP_NAME "ind_enip"
#define TIMEOUT_MS 2000
#define RETRY_S 5

enum class Type { Dint, Real, Bool };

struct TagSpec {
    std::string name;
    Type type;
};

// What the app asks for. The main loop sets it from the settings; the polling
// thread reads it, and opens the tags again when it changed.
struct Config {
    std::string address;
    int port = 44818;
    std::string path;
    std::vector<TagSpec> tags;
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
    AXParameter* params = nullptr;
    gint apply_pending  = 0;
    gint stopping       = 0;
    SharedConfig config;
};

// ------------------------------------------------------------------ the tags

// A tag name goes into libplctag's attribute string, where & and = have a
// meaning, so only the characters a ControlLogix tag name has are allowed
// (the colon is for program tags, such as Program:Main.Count).
static bool valid_name(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    for (char c : name) {
        if (!g_ascii_isalnum(c) && c != '_' && c != '.' && c != '[' && c != ']' && c != ':') {
            return false;
        }
    }
    return true;
}

static bool valid_text(const std::string& text) {
    return text.find_first_of("&=") == std::string::npos;
}

// Reads "Name:TYPE;Name:TYPE" into a list, and logs each entry it can't use.
static std::vector<TagSpec> parse_tags(const std::string& text) {
    std::vector<TagSpec> tags;
    gchar** entries = g_strsplit(text.c_str(), ";", -1);
    for (gchar** entry = entries; *entry; entry++) {
        std::string item = g_strstrip(*entry);
        if (item.empty()) {
            continue;
        }
        size_t colon = item.rfind(':');
        if (colon == std::string::npos) {
            syslog(LOG_WARNING, "Tags: \"%s\" has no type; write NAME:TYPE, such as Tank_Level:DINT", item.c_str());
            continue;
        }
        std::string name = item.substr(0, colon);
        gchar* type_text = g_ascii_strup(item.substr(colon + 1).c_str(), -1);
        std::string type_name = type_text;
        g_free(type_text);
        if (!valid_name(name)) {
            syslog(LOG_WARNING, "Tags: \"%s\" isn't a tag name", name.c_str());
        } else if (type_name == "DINT") {
            tags.push_back({name, Type::Dint});
        } else if (type_name == "REAL") {
            tags.push_back({name, Type::Real});
        } else if (type_name == "BOOL") {
            tags.push_back({name, Type::Bool});
        } else {
            syslog(LOG_WARNING, "Tags: %s has type \"%s\"; use DINT, REAL or BOOL", name.c_str(), type_name.c_str());
        }
    }
    g_strfreev(entries);
    return tags;
}

// One tag the thread has open. handle is libplctag's number for it, or 0.
struct OpenTag {
    TagSpec spec;
    int32_t handle = 0;
    std::string problem;  // the last problem, so it is logged once, not every second
};

// Is the PLC or the network the problem? libplctag answers every problem with
// a negative status. The others are about one tag, such as a wrong name: the
// PLC did answer.
static bool is_connection_problem(int status) {
    switch (status) {
        case PLCTAG_ERR_TIMEOUT:
        case PLCTAG_ERR_BAD_CONNECTION:
        case PLCTAG_ERR_BAD_GATEWAY:
        case PLCTAG_ERR_BAD_DEVICE:
        case PLCTAG_ERR_BAD_REPLY:
        case PLCTAG_ERR_BAD_STATUS:
        case PLCTAG_ERR_NO_RESOURCES:
        case PLCTAG_ERR_REMOTE_ERR:
        case PLCTAG_ERR_ABORT:
        case PLCTAG_ERR_OPEN:
        case PLCTAG_ERR_CLOSE:
        case PLCTAG_ERR_READ:
        case PLCTAG_ERR_WRITE:
            return true;
        default:
            return false;
    }
}

// The PLC sends each value's data type along, as a number: is it the type in
// Tags? Read as another type, the bytes make a number that looks real and is
// wrong.
static bool type_matches(const OpenTag& tag) {
    uint8_t type[64] = {};
    if (plc_tag_get_byte_array_attribute(tag.handle, "raw_tag_type_bytes", type, sizeof(type)) < 1) {
        return true;  // no type came along
    }
    switch (tag.spec.type) {
        case Type::Dint:
            return type[0] == 0xC4;
        case Type::Real:
            return type[0] == 0xCA;
        case Type::Bool:
            // One bit of a number, such as Status.3, has the number's type.
            return type[0] == 0xC1 || tag.spec.name.find('.') != std::string::npos;
    }
    return false;
}

static void close_tags(std::vector<OpenTag>& tags) {
    for (OpenTag& tag : tags) {
        if (tag.handle > 0) {
            plc_tag_destroy(tag.handle);
        }
        tag.handle = 0;
    }
}

// Opens the tags that aren't open yet. libplctag connects to the PLC the first
// time, and waits up to TIMEOUT_MS for it. Returns false if the PLC itself
// can't be reached; a tag the PLC doesn't have is logged and skipped.
static bool open_tags(const Config& config, std::vector<OpenTag>& tags, std::string& last_problem) {
    for (OpenTag& tag : tags) {
        if (tag.handle > 0) {
            continue;
        }
        std::string attributes = "protocol=ab-eip&plc=controllogix&gateway=" + config.address + ":" +
                                 std::to_string(config.port) + "&path=" + config.path + "&name=" + tag.spec.name;
        int32_t handle = plc_tag_create(attributes.c_str(), TIMEOUT_MS);
        if (handle < 0) {
            if (is_connection_problem(handle)) {
                std::string problem = "Can't reach the PLC at " + config.address + ":" + std::to_string(config.port) + ": " +
                                      plc_tag_decode_error(handle) + "; trying again every " + std::to_string(RETRY_S) + " s";
                if (problem != last_problem) {
                    syslog(LOG_WARNING, "%s", problem.c_str());
                    last_problem = problem;
                }
                return false;
            }
            std::string problem = std::string("Can't open tag ") + tag.spec.name + ": " + plc_tag_decode_error(handle);
            if (problem != tag.problem) {
                syslog(LOG_WARNING, "%s", problem.c_str());
                tag.problem = problem;
            }
            continue;
        }
        tag.handle = handle;
    }
    return true;
}

// Reads every open tag and returns the values as one line of text, such as
// "Tank_Level 52, Temp 24.8, Pump on". Returns false if the PLC went away.
static bool read_tags(std::vector<OpenTag>& tags, std::string& line, std::string& problem) {
    line.clear();
    for (OpenTag& tag : tags) {
        if (tag.handle <= 0) {
            continue;
        }
        int status = plc_tag_read(tag.handle, TIMEOUT_MS);
        if (is_connection_problem(status)) {
            problem = plc_tag_decode_error(status);
            return false;
        }
        if (status != PLCTAG_STATUS_OK || !type_matches(tag)) {
            std::string text = std::string("Can't read tag ") + tag.spec.name + ": " +
                               (status != PLCTAG_STATUS_OK ? plc_tag_decode_error(status) : "it has another type in the PLC");
            if (text != tag.problem) {
                syslog(LOG_WARNING, "%s", text.c_str());
                tag.problem = text;
            }
            plc_tag_destroy(tag.handle);
            tag.handle = 0;
            continue;
        }
        tag.problem.clear();
        // The data is in the tag's buffer; read it at offset 0 as the tag's type.
        gchar* value = nullptr;
        switch (tag.spec.type) {
            case Type::Dint:
                value = g_strdup_printf("%d", plc_tag_get_int32(tag.handle, 0));
                break;
            case Type::Real:
                value = g_strdup_printf("%.7g", plc_tag_get_float32(tag.handle, 0));
                break;
            case Type::Bool:
                value = g_strdup(plc_tag_get_uint8(tag.handle, 0) ? "on" : "off");
                break;
        }
        if (!line.empty()) {
            line += ", ";
        }
        line += tag.spec.name + " " + value;
        g_free(value);
    }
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

// The polling thread: open the tags, read them, log what changed, wait, repeat.
// libplctag blocks while it talks to the PLC, which the main loop must never do.
static gpointer poll_plc(gpointer data) {
    App& app = *static_cast<App*>(data);
    std::vector<OpenTag> tags;
    unsigned opened_changes = 0;
    std::string last_line;
    std::string last_problem;  // so the same problem is logged once, not every 5 s
    bool connected = false;
    gint64 next_open = 0;  // when to try the tags that aren't open again

    while (!g_atomic_int_get(&app.stopping)) {
        unsigned changes = 0;
        Config config    = app.config.get(changes);
        if (tags.empty() || changes != opened_changes) {
            close_tags(tags);
            tags.clear();
            for (const TagSpec& spec : config.tags) {
                tags.push_back({spec, 0, ""});
            }
            opened_changes = changes;
            last_line.clear();
            last_problem.clear();
            connected = false;
            next_open = 0;
        }
        if (config.address.empty() || tags.empty()) {
            std::string problem = config.address.empty() ? "Set PlcAddress to the PLC's address" : "Set Tags to read, such as Tank_Level:DINT";
            if (problem != last_problem) {
                syslog(LOG_WARNING, "%s", problem.c_str());
                last_problem = problem;
            }
            wait(app, RETRY_S, changes);
            continue;
        }
        // Tags that aren't open yet (the PLC was away, or has no such tag) are tried
        // again every RETRY_S, while the open ones are read every poll.
        bool unopened = false;
        for (const OpenTag& tag : tags) {
            unopened = unopened || tag.handle <= 0;
        }
        bool opened_ok = true;
        if (unopened && g_get_monotonic_time() >= next_open) {
            opened_ok = open_tags(config, tags, last_problem);
            next_open = g_get_monotonic_time() + RETRY_S * G_USEC_PER_SEC;
        }
        if (!opened_ok) {
            close_tags(tags);  // start again from the connection when the PLC is back
            connected = false;
            last_line.clear();
            wait(app, RETRY_S, changes);
            continue;
        }
        std::string line, problem;
        if (!read_tags(tags, line, problem)) {
            last_problem = std::string("Lost the PLC: ") + problem;
            syslog(LOG_WARNING, "%s", last_problem.c_str());
            close_tags(tags);
            connected = false;
            next_open = 0;
            last_line.clear();
            wait(app, RETRY_S, changes);
            continue;
        }
        bool have_open_tag = false;
        for (const OpenTag& tag : tags) {
            have_open_tag = have_open_tag || tag.handle > 0;
        }
        if (!have_open_tag) {
            if (connected) {
                syslog(LOG_WARNING, "No tag could be read");
                connected = false;
            }
            wait(app, config.poll_seconds, changes);
            continue;
        }
        if (!connected) {
            syslog(LOG_INFO, "Connected to the PLC at %s:%d", config.address.c_str(), config.port);
            connected = true;
            last_problem.clear();
        }
        if (line != last_line) {
            syslog(LOG_INFO, "%s", line.empty() ? "No tag could be read" : line.c_str());
            last_line = line;
        }
        wait(app, config.poll_seconds, changes);
    }
    close_tags(tags);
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

static std::string read_text(App& app, const char* name) {
    gchar* value = nullptr;
    std::string text;
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        text = g_strstrip(value);
    }
    g_free(value);
    return text;
}

static gboolean apply_settings(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    g_atomic_int_set(&app.apply_pending, 0);
    Config config;
    config.address      = read_text(app, "PlcAddress");
    config.path         = read_text(app, "Path");
    config.port         = CLAMP(read_number(app, "PlcPort", 44818), 1, 65535);
    config.poll_seconds = CLAMP(read_number(app, "PollSeconds", 1), 1, 60);
    config.tags         = parse_tags(read_text(app, "Tags"));
    if (!valid_text(config.address) || !valid_text(config.path)) {
        syslog(LOG_WARNING, "PlcAddress and Path can't contain & or =");
        config.address.clear();
    }
    app.config.set(config);
    syslog(LOG_INFO, "PLC %s:%d, path %s, %zu tag(s) every %d s",
           config.address.empty() ? "(not set)" : config.address.c_str(), config.port, config.path.c_str(),
           config.tags.size(), config.poll_seconds);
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

    plc_tag_set_debug_level(PLCTAG_DEBUG_NONE);  // libplctag's own log would go to the app's stderr
    app.params = ax_parameter_new(APP_NAME, &error);
    if (!app.params) {
        syslog(LOG_ERR, "Could not open parameters: %s", error->message);
        return EXIT_FAILURE;
    }
    for (const char* name : {"PlcAddress", "PlcPort", "Path", "Tags", "PollSeconds"}) {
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
    plc_tag_shutdown();
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
