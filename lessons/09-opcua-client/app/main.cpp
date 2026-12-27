// Industrial 9: the camera is an OPC UA client.
//
// A plant's values often live in an OPC UA server: a PLC, a gateway, a SCADA
// system. This app connects to one as a client, subscribes to up to five
// named nodes, and gets a message each time one changes, so it doesn't ask
// again and again (polling). It then:
//   - shows the values as one line of text on the video, with the camera's
//     dynamic text, as lesson 8 does;
//   - turns the first node into a camera event: "Value high" is on while its
//     value is above HighAbove;
//   - never shows a number that the server marked Bad: that node shows "--"
//     and the log says why;
//   - connects again when the server goes away and comes back.
//
// Settings (on the camera's settings page, or with cam.sh set):
//   Endpoint     the server's address, such as opc.tcp://192.168.2.12:4840
//   Nodes        what to watch: label=nodeid, separated by "|", at most 5.
//                Example: Level=ns=2;s=Tank/Level|Temp=ns=2;s=Tank/Temperature
//   PublishMs    how often the server may send changes, in ms, 100 to 60000
//   HighAbove    the limit for the first node, in its own units
//   OfflineText  the text on the video while the server can't be reached
//   TextIndex    which dynamic text, 1 to 16: #D1 to #D16
//   Channel      the video channel of the overlay, 1 for most cameras
//
// The security mode is None in this lesson. The app only reads: it never
// writes to the server.

#include <axsdk/axevent.h>
#include <axsdk/axparameter.h>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <curl/curl.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>
#include <map>
#include <mutex>
#include <open62541/client_config_default.h>
#include <open62541/client_highlevel.h>
#include <open62541/client_subscriptions.h>
#include <string>
#include <syslog.h>
#include <vector>

#include "nodes.h"

#define APP_NAME "ind_uaclient"
#define APP_LABEL "Industrial 9 OPC UA client"
#define TIMEOUT_S 5
#define RETRY_S 5
#define NODE_RETRY_S 10
#define CHECK_S 10  // how often to ask the server if it is still there
#define OVERLAY_URL "http://127.0.0.12/axis-cgi/dynamicoverlay.cgi"
#define VAPIX_ACCOUNT "ind-uaclient"
#define OVERLAY_MAX 512  // the documented limit for one text overlay, in characters

// What the app does. The main loop sets it from the settings; the client
// thread reads it, and starts again when it changes.
struct Config {
    std::string endpoint;
    std::vector<NodeSpec> nodes;
    int publish_ms = 500;
    std::string offline_text;
    int text_index = 1;
    int channel    = 1;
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
    bool have_first        = false;  // the first node's last good value, main loop only
    double first_value     = 0;
    gint apply_pending     = 0;
    gint stopping          = 0;
    // So the same problem is logged once, not every 5 s: one entry for each
    // source of problems (the server, the overlay, each node).
    std::map<std::string, std::string> last_problem;
    SharedConfig config;
    UA_Logger logger{};
};

// ---------------------------------------------------- log lines, on the main loop

static void send_high(App& app, bool active) {
    gboolean value          = active;
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "active", nullptr, &value, AX_VALUE_TYPE_BOOL, nullptr);
    AXEvent* event = ax_event_new2(set, nullptr);
    ax_event_handler_send_event(app.events, app.high_event, event, nullptr);
    ax_event_free(event);
    ax_event_key_value_set_free(set);
}

// Compares the first node's value with the limit, and sends the event when
// the answer changed. With no good value (the node is Bad, or the server is
// gone), the event is off: the app never acts on a value it can't trust.
// Main loop only.
static void check_high(App& app) {
    if (!app.have_first) {
        if (app.high) {
            app.high = false;
            send_high(app, false);
            syslog(LOG_INFO, "Value high is now OFF (no good value)");
        }
        return;
    }
    const bool high = app.first_value > app.high_above;
    if (high != app.high) {
        app.high = high;
        send_high(app, high);
        syslog(LOG_INFO, "Value high is now %s (%s, limit %d)", high ? "ON" : "OFF",
               format_number(app.first_value).c_str(), app.high_above);
    }
}

// What the client thread has to say. It hands each message to the main loop
// with g_idle_add(): the log's "once" bookkeeping, settings and events belong
// to the main loop.
struct Message {
    App* app;
    std::string key;  // the source of the message: "server", "overlay" or "node:<label>"
    bool ok;          // false: a problem, logged once until it clears
    std::string text;
    bool first = false;       // news about the first node, for the event
    bool first_good = false;  // it has a good value: number
    double number = 0;
};

static gboolean on_message(gpointer data) {
    Message* message = static_cast<Message*>(data);
    App& app         = *message->app;
    if (message->first) {
        app.have_first  = message->first_good;
        app.first_value = message->number;
        check_high(app);
    } else if (!message->ok) {
        std::string& last = app.last_problem[message->key];
        if (message->text != last) {
            syslog(LOG_WARNING, "%s", message->text.c_str());
            last = message->text;
        }
    } else {
        syslog(LOG_INFO, "%s", message->text.c_str());
        app.last_problem[message->key].clear();
    }
    delete message;
    return G_SOURCE_REMOVE;
}

static void post(App& app, const std::string& key, bool ok, const std::string& text) {
    g_idle_add(on_message, new Message{&app, key, ok, text});
}

static void tell(App& app, bool overlay, bool ok, const std::string& text) {
    post(app, overlay ? "overlay" : "server", ok, text);
}

// The first node's news for the event: a good value, or none (good false).
static void tell_first(App& app, bool good, double number = 0) {
    g_idle_add(on_message, new Message{&app, "", true, "", true, good, number});
}

// open62541 logs through a UA_Logger. This one sends its warnings and errors
// to the app's log, formatted with open62541's own formatter.
static void log_to_syslog(void*, UA_LogLevel level, UA_LogCategory, const char* msg, va_list args) {
    if (level < UA_LOGLEVEL_WARNING) {
        return;
    }
    // When the app deletes its subscription, answers to publish requests that
    // are still on the way arrive late. That is expected, so it isn't logged.
    if (strstr(msg, "unknown Subscription")) {
        return;
    }
    UA_String line = UA_STRING_NULL;
    UA_String_vformat(&line, msg, args);
    syslog(level >= UA_LOGLEVEL_ERROR ? LOG_ERR : LOG_WARNING, "open62541: %.*s", static_cast<int>(line.length),
           reinterpret_cast<const char*>(line.data));
    UA_String_clear(&line);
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
// not remembered as sent; the client thread tries again every RETRY_S seconds.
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


// ------------------------------------------------- OPC UA, on the client thread

// What the client knows about one watched node.
struct Reading {
    std::string label;
    std::string id;
    UA_NodeId node         = UA_NODEID_NULL;
    bool monitored         = false;  // the server accepted the subscription to this node
    bool have              = false;  // a notification has arrived
    bool good              = false;  // the last one was Good, and a number we can show
    double value           = 0;
    UA_StatusCode status   = UA_STATUSCODE_GOOD;
    bool logged            = false;  // the status below was already logged
    UA_StatusCode logged_status = UA_STATUSCODE_GOOD;
};

// One connection's state. The data change callback, which runs inside
// UA_Client_run_iterate() on this same thread, fills it in.
struct Session {
    App* app;
    std::vector<Reading> readings;  // never resized after the start, so pointers to it stay valid
    bool changed = false;           // a notification arrived since the text was last made
    bool lost    = false;           // the subscription went quiet
    ~Session() {
        for (Reading& reading : readings) {
            UA_NodeId_clear(&reading.node);
        }
    }
};

// A number from a value, for the types a PLC uses. False for any other type.
template <typename T>
static bool as_number(const UA_Variant* variant, const UA_DataType* type, double& number) {
    if (!UA_Variant_hasScalarType(variant, type)) {
        return false;
    }
    number = static_cast<double>(*static_cast<const T*>(variant->data));
    return true;
}

static bool to_number(const UA_Variant* v, double& n) {
    return as_number<UA_Double>(v, &UA_TYPES[UA_TYPES_DOUBLE], n) || as_number<UA_Float>(v, &UA_TYPES[UA_TYPES_FLOAT], n) ||
           as_number<UA_Int16>(v, &UA_TYPES[UA_TYPES_INT16], n) || as_number<UA_UInt16>(v, &UA_TYPES[UA_TYPES_UINT16], n) ||
           as_number<UA_Int32>(v, &UA_TYPES[UA_TYPES_INT32], n) || as_number<UA_UInt32>(v, &UA_TYPES[UA_TYPES_UINT32], n) ||
           as_number<UA_Int64>(v, &UA_TYPES[UA_TYPES_INT64], n) || as_number<UA_UInt64>(v, &UA_TYPES[UA_TYPES_UINT64], n) ||
           as_number<UA_SByte>(v, &UA_TYPES[UA_TYPES_SBYTE], n) || as_number<UA_Byte>(v, &UA_TYPES[UA_TYPES_BYTE], n) ||
           as_number<UA_Boolean>(v, &UA_TYPES[UA_TYPES_BOOLEAN], n);
}

// The server sent a new value for a node. This is the heart of the lesson:
// only a Good status with a number we understand counts as a value.
static void on_data(UA_Client* client, UA_UInt32, void*, UA_UInt32, void* monitored, UA_DataValue* data) {
    Session& session = *static_cast<Session*>(UA_Client_getContext(client));
    Reading& reading = *static_cast<Reading*>(monitored);
    UA_StatusCode status = data->hasStatus ? data->status : UA_STATUSCODE_GOOD;
    double number        = 0;
    bool good            = false;
    if (UA_StatusCode_isGood(status)) {
        if (data->hasValue && to_number(&data->value, number)) {
            good = true;
        } else {
            status = UA_STATUSCODE_BADTYPEMISMATCH;  // Good, but not a number we can show
        }
    }
    reading.have   = true;
    reading.good   = good;
    reading.value  = good ? number : 0;
    reading.status = status;
    session.changed = true;

    // Log the first value, and every change of status: not every value.
    if (!reading.logged || reading.logged_status != status) {
        reading.logged        = true;
        reading.logged_status = status;
        const std::string who = reading.label + " (" + reading.id + ")";
        if (good) {
            post(*session.app, "node:" + reading.label, true, who + " = " + format_number(number) + ", Good");
        } else {
            post(*session.app, "node:" + reading.label, false,
                 who + " has status " + UA_StatusCode_name(status) + ": shown as --, not as a number");
        }
    }
    if (&reading == &session.readings[0]) {
        tell_first(*session.app, good, number);
    }
}

static void on_inactive(UA_Client* client, UA_UInt32, void*) {
    static_cast<Session*>(UA_Client_getContext(client))->lost = true;
}

// Subscribes to one node. A refusal, such as BadNodeIdUnknown for a node that
// isn't there, is logged once; the node shows "--" and is tried again later.
static void monitor(UA_Client* client, UA_UInt32 subscription, Reading& reading, const Config& config, Session& session) {
    UA_MonitoredItemCreateRequest item = UA_MonitoredItemCreateRequest_default(reading.node);
    item.requestedParameters.samplingInterval = config.publish_ms;
    UA_MonitoredItemCreateResult result = UA_Client_MonitoredItems_createDataChange(
        client, subscription, UA_TIMESTAMPSTORETURN_BOTH, item, &reading, on_data, nullptr);
    if (result.statusCode != UA_STATUSCODE_GOOD) {
        reading.have = true;
        reading.good = false;
        session.changed = true;
        if (&reading == &session.readings[0]) {
            tell_first(*session.app, false);
        }
        post(*session.app, "node:" + reading.label, false,
             "Can't watch " + reading.label + " (" + reading.id + "): " + UA_StatusCode_name(result.statusCode) +
                 "; trying again every " + std::to_string(NODE_RETRY_S) + " s");
    } else {
        reading.monitored = true;
    }
    UA_MonitoredItemCreateResult_clear(&result);
}

// The server didn't answer the question whether it's still there.
static void on_no_answer(UA_Client* client) {
    static_cast<Session*>(UA_Client_getContext(client))->lost = true;
}

static UA_Client* new_client(App& app, Session& session) {
    UA_ClientConfig client_config;
    memset(&client_config, 0, sizeof(client_config));
    client_config.logging       = &app.logger;
    client_config.timeout       = TIMEOUT_S * 1000;
    client_config.clientContext = &session;
    // If the server sends nothing for a while, the callback says so.
    client_config.subscriptionInactivityCallback = on_inactive;
    // That can take ten times PublishMs. So also ask the server for its state
    // every CHECK_S seconds, to notice a power cut or a pulled cable sooner.
    client_config.inactivityCallback        = on_no_answer;
    client_config.connectivityCheckInterval = CHECK_S * 1000;
    if (UA_ClientConfig_setDefault(&client_config) != UA_STATUSCODE_GOOD) {
        return nullptr;
    }
    return UA_Client_newWithConfig(&client_config);
}

// True when every node has a first answer, a value or a refusal. The text
// waits for that, so the video doesn't show "--" for a moment at each start.
static bool all_have(const Session& session) {
    for (const Reading& reading : session.readings) {
        if (!reading.have) {
            return false;
        }
    }
    return true;
}

// The text for the video: each node's label and value, "--" when there is no
// good value.
static std::string overlay_text(const Session& session) {
    std::string text;
    for (const Reading& reading : session.readings) {
        if (!text.empty()) {
            text += "  ";
        }
        text += format_reading(reading.label, reading.good, reading.value);
    }
    return text;
}

// The client thread: connect, subscribe, listen, show; connect again when
// the server is gone. It may block on the network, which the main loop must
// never do.
static gpointer run_client(gpointer data) {
    App& app = *static_cast<App*>(data);
    Overlay overlay;
    unsigned seen_changes = 0;
    std::string shown;
    bool logged         = false;
    bool showing_values = false;  // the text on the video is values, not the offline text
    Config used;                  // the settings before the ones in use

    while (!g_atomic_int_get(&app.stopping)) {
        unsigned changes = 0;
        Config config    = app.config.get(changes);
        if (changes != seen_changes) {  // new settings: send the text again
            if (showing_values && (used.text_index != config.text_index || used.channel != config.channel)) {
                logged = false;  // another place: don't leave the last numbers in the old one
                show(app, overlay, used, config.offline_text, "OPC UA offline", shown, logged);
                showing_values = false;
            }
            used = config;
            seen_changes = changes;
            shown.clear();
            logged = false;
        }
        if (config.endpoint.empty() || config.nodes.empty()) {
            tell(app, false, false, "Set Endpoint and Nodes to the server and the nodes to watch");
            tell_first(app, false);
            if (showing_values) {
                showing_values = false;
                logged = false;
            }
            show(app, overlay, config, config.offline_text, "OPC UA offline", shown, logged);
            wait(app, RETRY_S, changes);
            continue;
        }

        Session session{&app, {}, false, false};
        session.readings.resize(config.nodes.size());
        for (size_t i = 0; i < config.nodes.size(); i++) {
            Reading& reading = session.readings[i];
            reading.label    = config.nodes[i].label;
            reading.id       = config.nodes[i].id;
            const std::string id = reading.id;
            UA_String text       = {id.size(), reinterpret_cast<UA_Byte*>(const_cast<char*>(id.c_str()))};
            if (UA_NodeId_parse(&reading.node, text) != UA_STATUSCODE_GOOD) {
                post(app, "node:" + reading.label, false,
                     "'" + id + "' is not a node ID. Write it like ns=2;s=Tank/Level");
                reading.have = true;
                if (i == 0) {
                    tell_first(app, false);
                }
            }
        }

        UA_Client* client = new_client(app, session);
        if (!client) {
            tell(app, false, false, "Could not create the OPC UA client");
            wait(app, RETRY_S, changes);
            continue;
        }
        UA_StatusCode status = UA_Client_connect(client, config.endpoint.c_str());
        bool up              = false;
        UA_UInt32 subscription = 0;
        if (status != UA_STATUSCODE_GOOD) {
            tell(app, false, false,
                 "Can't reach the OPC UA server at " + config.endpoint + ": " + UA_StatusCode_name(status) +
                     "; trying again every " + std::to_string(RETRY_S) + " s");
        } else {
            UA_CreateSubscriptionRequest request = UA_CreateSubscriptionRequest_default();
            request.requestedPublishingInterval  = config.publish_ms;
            UA_CreateSubscriptionResponse response =
                UA_Client_Subscriptions_create(client, request, nullptr, nullptr, nullptr);
            if (response.responseHeader.serviceResult != UA_STATUSCODE_GOOD) {
                tell(app, false, false,
                     std::string("Could not create a subscription: ") +
                         UA_StatusCode_name(response.responseHeader.serviceResult));
            } else {
                subscription = response.subscriptionId;
                up           = true;
                tell(app, false, true,
                     "Connected to the OPC UA server at " + config.endpoint + ", subscribed every " +
                         std::to_string(static_cast<int>(response.revisedPublishingInterval)) + " ms");
                for (Reading& reading : session.readings) {
                    if (!UA_NodeId_isNull(&reading.node)) {
                        monitor(client, subscription, reading, config, session);
                    }
                }
            }
            UA_CreateSubscriptionResponse_clear(&response);
        }

        // Listen: run_iterate() waits up to 100 ms for the server's messages
        // and calls on_data() for each change.
        gint64 retried = g_get_monotonic_time();
        gint64 shown_at = 0;  // the last overlay call, to try a failed one again
        std::string reason;
        while (up && !g_atomic_int_get(&app.stopping)) {
            unsigned now = 0;
            app.config.get(now);
            if (now != changes) {
                break;  // new settings: connect again with them
            }
            UA_StatusCode result = UA_Client_run_iterate(client, 100);
            UA_SecureChannelState channel;
            UA_SessionState session_state;
            UA_StatusCode connect_status;
            UA_Client_getState(client, &channel, &session_state, &connect_status);
            if (session.lost || channel != UA_SECURECHANNELSTATE_OPEN || session_state != UA_SESSIONSTATE_ACTIVATED) {
                reason = "the connection was closed";
                if (session.lost) {
                    reason = "the server stopped sending";
                } else if (result != UA_STATUSCODE_GOOD) {
                    reason = UA_StatusCode_name(result);
                } else if (connect_status != UA_STATUSCODE_GOOD) {
                    reason = UA_StatusCode_name(connect_status);
                }
                break;
            }
            if (g_get_monotonic_time() - retried > NODE_RETRY_S * G_USEC_PER_SEC) {
                retried = g_get_monotonic_time();
                for (Reading& reading : session.readings) {
                    if (!reading.monitored && !UA_NodeId_isNull(&reading.node)) {
                        monitor(client, subscription, reading, config, session);
                    }
                }
            }
            // A subscription only sends changes, so a failed overlay call is
            // also tried again by time, or steady values would never show.
            const bool due = shown_at == 0 || g_get_monotonic_time() - shown_at >= RETRY_S * G_USEC_PER_SEC;
            if (all_have(session) && ((session.changed && (logged || due)) || (!logged && due))) {
                session.changed = false;
                shown_at        = g_get_monotonic_time();
                if (!showing_values) {
                    showing_values = true;
                    logged         = false;
                }
                show(app, overlay, config, overlay_text(session), "values", shown, logged);
            }
        }
        if (up) {
            if (reason.empty()) {  // we leave on our own: end the subscription first, so the server stops publishing
                UA_Client_Subscriptions_deleteSingle(client, subscription);
            }
            UA_Client_disconnect(client);
        }
        UA_Client_delete(client);
        if (g_atomic_int_get(&app.stopping)) {
            break;
        }
        unsigned now = 0;
        app.config.get(now);
        if (up && now != changes) {
            continue;  // new settings: connect again at once
        }
        // The server is gone, or never answered: show the offline text and try again.
        if (up) {
            tell(app, false, false,
                 "Lost the OPC UA server at " + config.endpoint + ": " + reason + "; trying again every " +
                     std::to_string(RETRY_S) + " s");
        }
        if (showing_values) {
            showing_values = false;
            logged         = false;
        }
        tell_first(app, false);
        show(app, overlay, config, config.offline_text, "OPC UA offline", shown, logged);
        wait(app, RETRY_S, changes);
    }
    if (showing_values) {  // nobody updates the numbers any more: don't leave the last ones on the video
        logged = false;
        show(app, overlay, used, used.offline_text, "OPC UA offline", shown, logged);
    }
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
    gchar* value     = nullptr;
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
    config.endpoint = trim(read_text(app, "Endpoint", ""));
    std::string problems;
    config.nodes        = parse_nodes(read_text(app, "Nodes", ""), problems);
    config.publish_ms   = CLAMP(read_number(app, "PublishMs", 500), 100, 60000);
    config.offline_text = read_text(app, "OfflineText", "OPC UA offline");
    config.text_index   = CLAMP(read_number(app, "TextIndex", 1), 1, 16);
    config.channel      = CLAMP(read_number(app, "Channel", 1), 1, 16);
    app.high_above      = CLAMP(read_number(app, "HighAbove", 80), 0, 65535);
    app.config.set(config);
    syslog(LOG_INFO, "OPC UA server %s, %zu node(s), every %d ms; Value high above %d; text #D%d on channel %d",
           config.endpoint.empty() ? "(not set)" : config.endpoint.c_str(), config.nodes.size(), config.publish_ms,
           app.high_above, config.text_index, config.channel);
    if (!problems.empty()) {
        syslog(LOG_WARNING, "Nodes setting: %s", trim(problems).c_str());
    }
    check_high(app);  // a new limit can change the event at once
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
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        syslog(LOG_ERR, "Could not start libcurl");
        return EXIT_FAILURE;
    }
    app.logger.log = log_to_syslog;
    app.events     = ax_event_handler_new();
    declare_high(app);
    for (const char* name : {"Endpoint", "Nodes", "PublishMs", "HighAbove", "OfflineText", "TextIndex", "Channel"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    apply_settings(&app);

    // The event's first state, once the declaration is in place (Foundations 3).
    g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
        App& app = *static_cast<App*>(data);
        send_high(app, app.high);
        return G_SOURCE_REMOVE;
    }, &app);
    GThread* client = g_thread_new("opcua", run_client, &app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    g_atomic_int_set(&app.stopping, 1);
    g_thread_join(client);
    // The events are not undeclared here, nor the handler freed: with the main
    // loop stopped, those calls wait 2 seconds for each event. The camera
    // removes the events when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    curl_global_cleanup();
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
