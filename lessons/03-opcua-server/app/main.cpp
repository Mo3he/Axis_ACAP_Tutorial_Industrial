// Industrial 3: the camera as an OPC UA server.
//
// OPC UA is how newer plant systems talk: a server offers an address space of
// nodes, with names, types, units in the description, and timestamps, and a
// client browses it, reads values, subscribes to changes and writes settings.
// This app offers the camera in it, with the open62541 library:
//
//   Objects
//   └── Camera
//       ├── Temperature   Double, °C, the chip temperature
//       ├── CpuLoad       Double, the 1-minute average
//       ├── Uptime        UInt32, seconds
//       ├── TooHotAbove   Int32, °C, writable: the same as the app's setting
//       ├── TooHot        Boolean, the temperature is above TooHotAbove
//       └── Input1 ...    Boolean, the camera's digital inputs, as they report
//
// Settings (on the camera's settings page, or with cam.sh set):
//   Port         the TCP port to listen on, 4840 by default
//   TooHotAbove  the temperature limit in °C, 70 by default

#include <axsdk/axevent.h>
#include <axsdk/axparameter.h>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <glib-unix.h>
#include <glib.h>
#include <map>
#include <open62541/plugin/log.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <string>
#include <syslog.h>

#define APP_NAME "ind_opcua"
#define NAMESPACE "https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial"

struct App {
    AXParameter* params    = nullptr;
    AXEventHandler* events = nullptr;
    UA_Server* server      = nullptr;
    UA_Logger logger{};
    UA_UInt16 ns      = 0;  // our namespace's index
    int port          = 0;
    int too_hot_above = 70;
    std::map<int, bool> inputs;  // port number from 1, active or not
    guint subscription = 0;
    gint apply_pending = 0;
};

// open62541's helpers take char*, but don't change it.
static char* text(const char* s) {
    return const_cast<char*>(s);
}

static UA_NodeId node(App& app, const std::string& name) {
    return UA_NODEID_STRING(app.ns, text(name.c_str()));
}

// ----------------------------------------------------------------- logging

// open62541 logs through a UA_Logger. This one sends its warnings and errors
// to the app's log, formatted with open62541's own formatter, which knows
// extra codes such as %N for a node ID.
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

// --------------------------------------------------------------- the nodes

static void add_variable(App& app, const std::string& name, const char* description, const UA_DataType* type,
                         const void* value, bool writable = false) {
    UA_VariableAttributes attributes = UA_VariableAttributes_default;
    attributes.displayName           = UA_LOCALIZEDTEXT(text("en-US"), text(name.c_str()));
    attributes.description           = UA_LOCALIZEDTEXT(text("en-US"), text(description));
    attributes.dataType              = type->typeId;
    attributes.valueRank             = UA_VALUERANK_SCALAR;
    // Some clients, such as Python's asyncua, send the time with each write;
    // that needs TIMESTAMPWRITE too. The app keeps only the value.
    attributes.accessLevel =
        UA_ACCESSLEVELMASK_READ | (writable ? UA_ACCESSLEVELMASK_WRITE | UA_ACCESSLEVELMASK_TIMESTAMPWRITE : 0);
    UA_Variant_setScalar(&attributes.value, const_cast<void*>(value), type);
    UA_Server_addVariableNode(app.server, node(app, name), node(app, "Camera"),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT), UA_QUALIFIEDNAME(app.ns, text(name.c_str())),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE), attributes, nullptr, nullptr);
}

static void set_value(App& app, const std::string& name, const UA_DataType* type, const void* value) {
    UA_Variant variant;
    UA_Variant_setScalar(&variant, const_cast<void*>(value), type);
    UA_Server_writeValue(app.server, node(app, name), variant);  // copies the value
}

static void add_input(App& app, int input, bool active) {
    UA_Boolean value = active;
    add_variable(app, "Input" + std::to_string(input), "The camera's digital input: true while it's active",
                 &UA_TYPES[UA_TYPES_BOOLEAN], &value);
}

// TooHotAbove reads and writes the app's own value, through these two
// callbacks: a client's write is checked, and saved as the setting.
static UA_StatusCode read_limit(UA_Server*, const UA_NodeId*, void*, const UA_NodeId*, void* context, UA_Boolean,
                                const UA_NumericRange*, UA_DataValue* value) {
    App& app         = *static_cast<App*>(context);
    UA_Int32 degrees = app.too_hot_above;
    UA_Variant_setScalarCopy(&value->value, &degrees, &UA_TYPES[UA_TYPES_INT32]);
    value->hasValue = true;
    return UA_STATUSCODE_GOOD;
}

static UA_StatusCode write_limit(UA_Server*, const UA_NodeId*, void*, const UA_NodeId*, void* context,
                                 const UA_NumericRange*, const UA_DataValue* value) {
    App& app = *static_cast<App*>(context);
    if (!value->hasValue || !UA_Variant_hasScalarType(&value->value, &UA_TYPES[UA_TYPES_INT32])) {
        return UA_STATUSCODE_BADTYPEMISMATCH;
    }
    UA_Int32 degrees = *static_cast<UA_Int32*>(value->value.data);
    if (degrees < 0 || degrees > 150) {
        return UA_STATUSCODE_BADOUTOFRANGE;  // the client sees why
    }
    // The server runs on the main loop, so this may save the setting directly.
    gchar* setting = g_strdup_printf("%d", degrees);
    ax_parameter_set(app.params, "TooHotAbove", setting, TRUE, nullptr);
    g_free(setting);
    app.too_hot_above = degrees;
    syslog(LOG_INFO, "TooHotAbove set to %d °C by an OPC UA client", degrees);
    return UA_STATUSCODE_GOOD;
}

// The address space: the Camera object under Objects, and its variables.
static void add_nodes(App& app) {
    app.ns = UA_Server_addNamespace(app.server, NAMESPACE);

    UA_ObjectAttributes camera = UA_ObjectAttributes_default;
    camera.displayName         = UA_LOCALIZEDTEXT(text("en-US"), text("Camera"));
    camera.description         = UA_LOCALIZEDTEXT(text("en-US"), text("The Axis device this app runs on"));
    UA_Server_addObjectNode(app.server, node(app, "Camera"), UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(app.ns, text("Camera")),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE), camera, nullptr, nullptr);

    UA_Double zero     = 0;
    UA_UInt32 seconds  = 0;
    UA_Boolean too_hot = false;
    UA_Int32 limit     = app.too_hot_above;
    add_variable(app, "Temperature", "The chip temperature in °C; 0 if the camera has no sensor",
                 &UA_TYPES[UA_TYPES_DOUBLE], &zero);
    add_variable(app, "CpuLoad", "The CPU load, the 1-minute average", &UA_TYPES[UA_TYPES_DOUBLE], &zero);
    add_variable(app, "Uptime", "Seconds since the camera started", &UA_TYPES[UA_TYPES_UINT32], &seconds);
    add_variable(app, "TooHot", "True while the temperature is above TooHotAbove", &UA_TYPES[UA_TYPES_BOOLEAN],
                 &too_hot);
    add_variable(app, "TooHotAbove", "The temperature limit in °C, 0 to 150; the app's setting",
                 &UA_TYPES[UA_TYPES_INT32], &limit, true);
    UA_Server_setNodeContext(app.server, node(app, "TooHotAbove"), &app);
    UA_CallbackValueSource limit_source = {read_limit, write_limit};
    UA_Server_setVariableNode_callbackValueSource(app.server, node(app, "TooHotAbove"), limit_source);

    for (const auto& [input, active] : app.inputs) {
        add_input(app, input, active);
    }
}

// ------------------------------------------------------------- the server

// The server runs on the main loop: every 50 ms, it gets a turn to accept
// connections and answer requests, without waiting. No threads needed.
static gboolean on_iterate(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    if (app.server) {
        UA_Server_run_iterate(app.server, false);
    }
    return G_SOURCE_CONTINUE;
}

static void stop_server(App& app) {
    if (app.server) {
        UA_Server_run_shutdown(app.server);
        UA_Server_delete(app.server);
        app.server = nullptr;
    }
}

static bool start_server(App& app, int port) {
    stop_server(app);
    UA_ServerConfig config;
    memset(&config, 0, sizeof(config));
    config.logging = &app.logger;
    UA_ServerConfig_setMinimal(&config, static_cast<UA_UInt16>(port), nullptr);
    app.server = UA_Server_newWithConfig(&config);
    if (!app.server) {
        syslog(LOG_ERR, "Could not create the OPC UA server");
        return false;
    }
    add_nodes(app);
    UA_StatusCode status = UA_Server_run_startup(app.server);
    if (status != UA_STATUSCODE_GOOD) {
        // open62541 logs why, in the line before: usually something else on the
        // device already uses the port. The app keeps running, so a new Port in
        // the settings fixes it without a reinstall.
        syslog(LOG_ERR, "Could not start the OPC UA server on port %d: %s. Set Port to another number.", port,
               UA_StatusCode_name(status));
        UA_Server_delete(app.server);  // it never started, so there's nothing to shut down
        app.server = nullptr;
        app.port   = 0;  // so setting any port, even the old one, tries again
        return false;
    }
    app.port = port;
    syslog(LOG_INFO, "OPC UA server at opc.tcp://<camera>:%d, namespace %s", port, NAMESPACE);
    return true;
}

// ---------------------------------------------------------- the readings

static double read_number(const char* path) {
    gchar* contents = nullptr;
    double value    = 0;
    if (g_file_get_contents(path, &contents, nullptr, nullptr)) {
        value = g_ascii_strtod(contents, nullptr);
    }
    g_free(contents);
    return value;
}

static gboolean on_tick(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    if (!app.server) {
        return G_SOURCE_CONTINUE;
    }
    UA_Double temperature = read_number("/sys/class/thermal/thermal_zone0/temp") / 1000.0;
    UA_Double load        = read_number("/proc/loadavg");
    UA_UInt32 uptime      = static_cast<UA_UInt32>(read_number("/proc/uptime"));
    UA_Boolean too_hot    = temperature > app.too_hot_above;
    set_value(app, "Temperature", &UA_TYPES[UA_TYPES_DOUBLE], &temperature);
    set_value(app, "CpuLoad", &UA_TYPES[UA_TYPES_DOUBLE], &load);
    set_value(app, "Uptime", &UA_TYPES[UA_TYPES_UINT32], &uptime);
    set_value(app, "TooHot", &UA_TYPES[UA_TYPES_BOOLEAN], &too_hot);
    return G_SOURCE_CONTINUE;
}

// The camera's digital inputs, from its "Digital input port" event, as in
// Inputs and outputs lesson 1. A variable appears for each input that reports.
static void on_input_event(guint, AXEvent* event, gpointer user_data) {
    App& app                      = *static_cast<App*>(user_data);
    const AXEventKeyValueSet* set = ax_event_get_key_value_set(event);
    gint port                     = -1;
    gboolean active               = FALSE;
    if (ax_event_key_value_set_get_integer(set, "port", nullptr, &port, nullptr) &&
        ax_event_key_value_set_get_boolean(set, "state", nullptr, &active, nullptr) && port >= 0) {
        const int input   = port + 1;  // the event counts from 0, people from 1
        const bool known  = app.inputs.count(input) > 0;
        app.inputs[input] = active;
        if (app.server && !known) {
            add_input(app, input, active);
        } else if (app.server) {
            UA_Boolean value = active;
            set_value(app, "Input" + std::to_string(input), &UA_TYPES[UA_TYPES_BOOLEAN], &value);
        }
    }
    ax_event_free(event);
}

static void subscribe_inputs(App& app) {
    AXEventKeyValueSet* set = ax_event_key_value_set_new();
    ax_event_key_value_set_add_key_value(set, "topic0", "tns1", "Device", AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_key_value(set, "topic1", "tnsaxis", "IO", AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_key_value(set, "topic2", "tnsaxis", "Port", AX_VALUE_TYPE_STRING, nullptr);
    ax_event_key_value_set_add_key_value(set, "port", nullptr, nullptr, AX_VALUE_TYPE_INT, nullptr);
    ax_event_key_value_set_add_key_value(set, "state", nullptr, nullptr, AX_VALUE_TYPE_BOOL, nullptr);
    GError* error = nullptr;
    if (!ax_event_handler_subscribe(app.events, set, &app.subscription, on_input_event, &app, &error)) {
        syslog(LOG_WARNING, "Could not subscribe to the input events: %s", error->message);
        g_error_free(error);
    }
    ax_event_key_value_set_free(set);
}

// --------------------------------------------------------------- settings

static int read_setting(App& app, const char* name, int fallback) {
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
    app.too_hot_above = CLAMP(read_setting(app, "TooHotAbove", 70), 0, 150);
    int port          = CLAMP(read_setting(app, "Port", 4840), 1024, 65535);
    if (port != app.port) {
        start_server(app, port);
    }
    syslog(LOG_INFO, "Too hot above %d °C", app.too_hot_above);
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
    app.logger.log = log_to_syslog;
    GError* error  = nullptr;

    app.params = ax_parameter_new(APP_NAME, &error);
    if (!app.params) {
        syslog(LOG_ERR, "Could not open parameters: %s", error->message);
        return EXIT_FAILURE;
    }
    for (const char* name : {"Port", "TooHotAbove"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    apply_settings(&app);
    app.events = ax_event_handler_new();
    subscribe_inputs(app);

    g_timeout_add(50, on_iterate, &app);
    on_tick(&app);
    g_timeout_add_seconds(1, on_tick, &app);

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    g_unix_signal_add(SIGTERM, on_signal, loop);
    g_unix_signal_add(SIGINT, on_signal, loop);
    g_main_loop_run(loop);

    stop_server(app);
    // The event handler and its subscription are not cleaned up here: with the
    // main loop stopped, those calls wait for it in vain, 2 seconds on our test
    // camera. The camera removes them when the app is gone.
    ax_parameter_free(app.params);
    g_main_loop_unref(loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
