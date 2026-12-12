// Industrial 7: camera alarms over OPC UA.
//
// Lesson 6 gave a PLC the camera's events as bits and counts. A SCADA system
// wants more: an alarm list, where each alarm has a time, a severity and a
// message, stays on the list until an operator acknowledges it, and is
// logged. OPC UA has that built in, as Alarms & Conditions. This app makes
// each event you choose an OPC UA alarm:
//
//   Objects
//   └── Camera          the source of the alarms, and an event notifier
//       ├── Virtual input 1        OffNormalAlarm
//       ├── Live stream accessed   OffNormalAlarm
//       └── Camera tampering       OffNormalAlarm
//
// An alarm is active while its event is on, with the message "... is on".
// When the event goes off, the alarm stays on the list until someone
// acknowledges it. An event without a state, such as tampering, raises its
// alarm and ends it at once: it stays on the list until acknowledged too.
//
// Settings (on the app's settings page, or with cam.sh set):
//   Port    the OPC UA server's TCP port, 4840 by default
//   Events  as in lesson 6, separated by ";", each with five fields,
//           separated by "|": a name, the event's topic, a source filter,
//           the name of its state, and the alarm's severity, 1 to 1000:
//             Virtual input 1|tns1:Device/tnsaxis:IO/VirtualInput|port:int=1|active|500

#include <algorithm>
#include <axsdk/axevent.h>
#include <axsdk/axparameter.h>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <glib-unix.h>
#include <glib.h>
#include <map>
#include <memory>
#include <open62541/plugin/log.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <sstream>
#include <string>
#include <syslog.h>
#include <vector>

// AXIS OS 11.11 doesn't have this function. Weak means it is null there;
// otherwise the app couldn't start.
#pragma weak ax_event_handler_unsubscribe_and_notify

#define APP_NAME "ind_uaalarms"
#define NAMESPACE "https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial"
#define MAX_EVENTS 32

struct App;

// One chosen event and its alarm.
struct Alarm {
    App* app     = nullptr;
    size_t index = 0;
    std::string name;
    std::vector<std::pair<std::string, std::string>> topic;  // namespace and name, one per level
    std::string source_key, source_value;                    // source_value empty: any source
    AXEventValueType source_type = AX_VALUE_TYPE_STRING;
    std::string state_key;             // empty: the event has no state, it only happens
    UA_UInt16 severity = 500;          // 1 to 1000
    std::map<std::string, bool> seen;  // each source's last state
    bool active         = false;       // the alarm's ActiveState
    bool acked          = true;        // nothing to acknowledge yet
    guint subscription  = 0;
    UA_NodeId condition = UA_NODEID_NULL;
};

struct App {
    AXParameter* params    = nullptr;
    AXEventHandler* events = nullptr;
    UA_Server* server      = nullptr;
    UA_Logger logger{};
    UA_UInt16 ns = 0;
    UA_NodeId camera;  // the Camera object, the alarms' source
    int port = 0;
    std::string events_setting;
    std::vector<std::unique_ptr<Alarm>> alarms;
    gint apply_pending = 0;
};

// open62541's helpers take char*, but don't change it.
static char* text(const char* s) {
    return const_cast<char*>(s);
}

static std::vector<std::string> split(const std::string& s, char separator) {
    std::vector<std::string> parts;
    std::stringstream stream(s);
    std::string part;
    while (std::getline(stream, part, separator)) {
        parts.push_back(part);
    }
    return parts;
}

// ------------------------------------------------------------- the events

// As in lesson 6, with a fifth field: the severity.
static bool parse_alarm(const std::string& entry, Alarm& alarm) {
    std::vector<std::string> fields = split(entry, '|');
    fields.resize(5);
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
    if (alarm.topic.empty() || alarm.name.empty()) {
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
    alarm.severity  = static_cast<UA_UInt16>(CLAMP(fields[4].empty() ? 500 : atoi(fields[4].c_str()), 1, 1000));
    return true;
}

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
            std::string result = value ? value : "";
            g_free(value);
            return result;
        }
    }
}

// --------------------------------------------------------------- the alarms

// A field of an alarm, such as its Message or Retain.
static void set_field(Alarm& alarm, const char* field, const void* value, const UA_DataType* type) {
    UA_Variant v;
    UA_Variant_setScalar(&v, const_cast<void*>(value), type);
    UA_StatusCode status =
        UA_Server_setConditionField(alarm.app->server, alarm.condition, &v, UA_QUALIFIEDNAME(0, text(field)));
    if (status != UA_STATUSCODE_GOOD) {
        syslog(LOG_WARNING, "Could not set %s of %s: %s", field, alarm.name.c_str(), UA_StatusCode_name(status));
    }
}

// The true or false of a state, such as ActiveState: its Id. The server
// changes the state's text to match, and may send an event, with the time of
// the written value as the event's Time: so the value carries one.
static void set_state(Alarm& alarm, const char* state, bool on) {
    UA_QualifiedName path[2]  = {UA_QUALIFIEDNAME(0, text(state)), UA_QUALIFIEDNAME(0, text("Id"))};
    UA_BrowsePathResult found = UA_Server_browseSimplifiedBrowsePath(alarm.app->server, alarm.condition, 2, path);
    UA_StatusCode status      = found.statusCode;
    if (status == UA_STATUSCODE_GOOD && found.targetsSize > 0) {
        UA_Boolean id = on;
        UA_DataValue value;
        UA_DataValue_init(&value);
        UA_Variant_setScalar(&value.value, &id, &UA_TYPES[UA_TYPES_BOOLEAN]);
        value.hasValue           = true;
        value.sourceTimestamp    = UA_DateTime_now();
        value.hasSourceTimestamp = true;
        status                   = UA_Server_writeDataValue(alarm.app->server, found.targets[0].targetId.nodeId, value);
    }
    UA_BrowsePathResult_clear(&found);
    if (status != UA_STATUSCODE_GOOD) {
        syslog(LOG_WARNING, "Could not set %s of %s: %s", state, alarm.name.c_str(), UA_StatusCode_name(status));
    }
}

static void set_message(Alarm& alarm, const std::string& message) {
    UA_LocalizedText m = UA_LOCALIZEDTEXT(text("en-US"), text(message.c_str()));
    set_field(alarm, "Message", &m, &UA_TYPES[UA_TYPES_LOCALIZEDTEXT]);
}

// The time of the event about to be sent. The server leaves Time and
// ReceiveTime at 0 (year 1601) unless the app sets them.
static void stamp(Alarm& alarm) {
    UA_DateTime now = UA_DateTime_now();
    set_field(alarm, "Time", &now, &UA_TYPES[UA_TYPES_DATETIME]);
    set_field(alarm, "ReceiveTime", &now, &UA_TYPES[UA_TYPES_DATETIME]);
}

// The alarm goes active. Retain puts it on the clients' alarm lists, and it
// needs a new acknowledgement. Setting ActiveState true makes the server send
// the event: the alarm, with its time, severity and message.
static void raise_alarm(Alarm& alarm, const std::string& message) {
    if (!alarm.app->server || alarm.active) {
        return;
    }
    UA_Boolean retain = true;
    set_message(alarm, message);
    set_field(alarm, "Retain", &retain, &UA_TYPES[UA_TYPES_BOOLEAN]);
    set_state(alarm, "AckedState", false);
    alarm.acked  = false;
    alarm.active = true;
    stamp(alarm);
    set_state(alarm, "ActiveState", true);
}

// The alarm goes inactive. It stays on the lists (Retain) until it has been
// acknowledged. The server sends no event for this change by itself, so the
// app does.
static void end_alarm(Alarm& alarm, const std::string& message) {
    if (!alarm.app->server || !alarm.active) {
        return;
    }
    UA_Boolean retain = !alarm.acked;
    alarm.active      = false;
    set_state(alarm, "ActiveState", false);
    set_message(alarm, message);
    set_field(alarm, "Retain", &retain, &UA_TYPES[UA_TYPES_BOOLEAN]);
    stamp(alarm);
    UA_Server_triggerConditionEvent(alarm.app->server, alarm.condition, alarm.app->camera, nullptr);
}

// An operator acknowledged the alarm. The server has set AckedState and the
// message "The alarm was acknowledged", and sends the event after this. If the
// event is already over, the alarm leaves the lists.
static UA_StatusCode on_acknowledged(UA_Server* server, const UA_NodeId* condition) {
    void* context = nullptr;
    UA_Server_getNodeContext(server, *condition, &context);
    if (!context) {
        return UA_STATUSCODE_GOOD;
    }
    Alarm& alarm = *static_cast<Alarm*>(context);
    alarm.acked  = true;
    stamp(alarm);
    if (!alarm.active) {
        UA_Boolean retain = false;
        set_field(alarm, "Retain", &retain, &UA_TYPES[UA_TYPES_BOOLEAN]);
    }
    syslog(LOG_INFO, "%s: acknowledged%s", alarm.name.c_str(), alarm.active ? ", still active" : "");
    return UA_STATUSCODE_GOOD;
}

// An event arrived. axevent calls this on the main loop, which also runs the
// server, so the alarm can be changed directly.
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
        // No state: it happened. The alarm goes active and ends at once.
        syslog(LOG_INFO, "%s%s happened: alarm", alarm.name.c_str(), from.c_str());
        raise_alarm(alarm, alarm.name + " happened");
        end_alarm(alarm, alarm.name + " happened");
    } else {
        gboolean on = FALSE;
        gint number = 0;
        if (!ax_event_key_value_set_get_boolean(set, alarm.state_key.c_str(), nullptr, &on, nullptr) &&
            ax_event_key_value_set_get_integer(set, alarm.state_key.c_str(), nullptr, &number, nullptr)) {
            on = number != 0;
        }
        auto before        = alarm.seen.find(source);
        bool first         = before == alarm.seen.end();
        bool was_on        = !first && before->second;
        alarm.seen[source] = on;
        // With any source, the event is on while any of them is. Unlike
        // lesson 6's count, an event that is on at the start raises its alarm:
        // the alarm is the state, not a change.
        bool any_on = std::any_of(alarm.seen.begin(), alarm.seen.end(), [](const auto& s) { return s.second; });
        if (first ? on : on != was_on) {
            syslog(LOG_INFO, "%s%s is %s", alarm.name.c_str(), from.c_str(), on ? "on" : "off");
        }
        if (any_on) {
            raise_alarm(alarm, alarm.name + " is on");
        } else {
            end_alarm(alarm, alarm.name + " is off");
        }
    }
    ax_event_free(event);
}

static void subscribe(App& app, Alarm& alarm) {
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    for (size_t i = 0; i < alarm.topic.size(); i++) {
        std::string key = "topic" + std::to_string(i);
        ax_event_key_value_set_add_key_value(set, key.c_str(), alarm.topic[i].first.c_str(),
                                             alarm.topic[i].second.c_str(), AX_VALUE_TYPE_STRING, nullptr);
    }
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
            alarm->subscription = 0;
        }
    }
}

// ----------------------------------------------------------------- OPC UA

static void log_to_syslog(void*, UA_LogLevel level, UA_LogCategory, const char* msg, va_list args) {
    if (level < UA_LOGLEVEL_WARNING) {
        return;
    }
    UA_String line = UA_STRING_NULL;
    UA_String_vformat(&line, msg, args);
    syslog(level >= UA_LOGLEVEL_ERROR ? LOG_ERR : LOG_WARNING, "open62541: %.*s", static_cast<int>(line.length),
           reinterpret_cast<const char*>(line.data));
    UA_String_clear(&line);
}

// The Camera object: the alarms' source. As an event notifier, under the
// Server object, clients that subscribe to events there get the alarms.
static void add_camera(App& app) {
    UA_ObjectAttributes attributes = UA_ObjectAttributes_default;
    attributes.displayName         = UA_LOCALIZEDTEXT(text("en-US"), text("Camera"));
    attributes.description         = UA_LOCALIZEDTEXT(text("en-US"), text("The camera, the source of its alarms"));
    attributes.eventNotifier       = UA_EVENTNOTIFIER_SUBSCRIBE_TO_EVENT;
    app.camera                     = UA_NODEID_STRING(app.ns, text("Camera"));
    UA_Server_addObjectNode(app.server, app.camera, UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(app.ns, text("Camera")),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE), attributes, nullptr, nullptr);
    UA_Server_addReference(app.server, UA_NODEID_NUMERIC(0, UA_NS0ID_SERVER),
                           UA_NODEID_NUMERIC(0, UA_NS0ID_HASNOTIFIER), UA_EXPANDEDNODEID_STRING(app.ns, text("Camera")),
                           true);
}

// One OffNormalAlarm for an event, under Camera, enabled, with its severity.
static void add_alarm(App& app, Alarm& alarm) {
    std::string id       = "Alarm" + std::to_string(alarm.index);
    UA_StatusCode status = UA_Server_createCondition(app.server, UA_NODEID_STRING(app.ns, text(id.c_str())),
                                                     UA_NODEID_NUMERIC(0, UA_NS0ID_OFFNORMALALARMTYPE),
                                                     UA_QUALIFIEDNAME(app.ns, text(alarm.name.c_str())), app.camera,
                                                     UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT), &alarm.condition);
    if (status != UA_STATUSCODE_GOOD) {
        syslog(LOG_WARNING, "Could not create the alarm for %s: %s", alarm.name.c_str(), UA_StatusCode_name(status));
        alarm.condition = UA_NODEID_NULL;
        return;
    }
    UA_Server_setNodeContext(app.server, alarm.condition, &alarm);
    set_field(alarm, "Severity", &alarm.severity, &UA_TYPES[UA_TYPES_UINT16]);
    set_state(alarm, "EnabledState", true);
    UA_Server_setConditionTwoStateVariableCallback(app.server, alarm.condition, app.camera, false, on_acknowledged,
                                                   UA_ENTERING_ACKEDSTATE);
}

static gboolean on_iterate(gpointer data) {
    App& app = *static_cast<App*>(data);
    if (app.server) {
        UA_Server_run_iterate(app.server, false);
    }
    return G_SOURCE_CONTINUE;
}

// The alarms go last: the server may still answer a client, such as an
// Acknowledge, while it shuts down, and each alarm node points to its Alarm.
static void stop_server(App& app) {
    if (app.server) {
        UA_Server_run_shutdown(app.server);
        UA_Server_delete(app.server);
        app.server = nullptr;
    }
    app.alarms.clear();
}

// Start the server with an alarm for each chosen event, then subscribe to
// the events. A new Events setting starts it again: alarms are part of the
// address space, so new alarms mean a new address space.
static void start_server(App& app, int port) {
    unsubscribe_all(app);
    stop_server(app);
    UA_ServerConfig config;
    memset(&config, 0, sizeof(config));
    config.logging = &app.logger;
    UA_ServerConfig_setMinimal(&config, static_cast<UA_UInt16>(port), nullptr);
    app.server = UA_Server_newWithConfig(&config);
    app.ns     = UA_Server_addNamespace(app.server, NAMESPACE);
    add_camera(app);

    for (const std::string& entry : split(app.events_setting, ';')) {
        if (entry.empty()) {
            continue;
        }
        auto alarm = std::make_unique<Alarm>();
        if (!parse_alarm(entry, *alarm)) {
            syslog(LOG_WARNING, "Skipping '%s': not name|topic|source|state|severity", entry.c_str());
            continue;
        }
        if (app.alarms.size() == MAX_EVENTS) {
            syslog(LOG_WARNING, "Only the first %d events are served; skipping %s", MAX_EVENTS, alarm->name.c_str());
            continue;
        }
        alarm->app   = &app;
        alarm->index = app.alarms.size();
        add_alarm(app, *alarm);
        app.alarms.push_back(std::move(alarm));
    }

    UA_StatusCode status = UA_Server_run_startup(app.server);
    if (status != UA_STATUSCODE_GOOD) {
        syslog(LOG_ERR, "Could not start the OPC UA server on port %d: %s. Set Port to another number.", port,
               UA_StatusCode_name(status));
        UA_Server_delete(app.server);
        app.server = nullptr;
        app.alarms.clear();
        app.port = 0;
        return;
    }
    app.port = port;
    syslog(LOG_INFO, "OPC UA server at opc.tcp://<camera>:%d, namespace %s", port, NAMESPACE);
    for (const auto& alarm : app.alarms) {
        syslog(LOG_INFO, "Alarm: %s (severity %u, %s)", alarm->name.c_str(), alarm->severity,
               alarm->state_key.empty() ? "happens" : "on and off");
        subscribe(app, *alarm);
    }
    if (app.alarms.empty()) {
        syslog(LOG_WARNING, "No events chosen: choose some on the settings page");
    }
}

// --------------------------------------------------------------- settings

static std::string read_text(App& app, const char* name, const char* fallback) {
    gchar* value = nullptr;
    std::string result(fallback);
    if (ax_parameter_get(app.params, name, &value, nullptr)) {
        result = value;
    }
    g_free(value);
    return result;
}

static gboolean apply_settings(gpointer data) {
    App& app = *static_cast<App*>(data);
    g_atomic_int_set(&app.apply_pending, 0);
    std::string events = read_text(app, "Events", "");
    int port           = CLAMP(atoi(read_text(app, "Port", "4840").c_str()), 1024, 65535);
    if (events != app.events_setting || port != app.port) {
        app.events_setting = events;
        start_server(app, port);
    }
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar*, const gchar*, gpointer data) {
    App& app = *static_cast<App*>(data);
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
    app.logger.log = log_to_syslog;
    GError* error  = nullptr;

    app.params = ax_parameter_new(APP_NAME, &error);
    if (!app.params) {
        syslog(LOG_ERR, "Could not open parameters: %s", error->message);
        return EXIT_FAILURE;
    }
    app.events = ax_event_handler_new();
    for (const char* name : {"Port", "Events"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    app.events_setting = "\x01";  // never a setting: the first apply starts the server
    apply_settings(&app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_timeout_add(50, on_iterate, &app);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    stop_server(app);
    // The event handler and its subscriptions are not cleaned up here: with the
    // main loop stopped, those calls wait until the camera kills the app, after
    // 15 seconds. The camera removes them when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
