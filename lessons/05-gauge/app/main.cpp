// Industrial 5: a dial gauge, read by the camera, as an OPC UA analog value.
//
// Plants are full of dial gauges no one wired up: pressure, temperature,
// flow. The camera reads one, as in OpenCV lesson 3, and serves the reading
// the way the plant's own instruments do: an OPC UA AnalogItem, with the
// gauge's range and its unit, and a status that says how sure it is.
//
//   Objects
//   └── Gauge
//       ├── Value         AnalogItem, Double: the reading, in the gauge's unit
//       │   ├── EURange           the scale: MinValue to MaxValue
//       │   └── EngineeringUnits  the unit, such as bar, as a UNECE code
//       ├── AboveAlarm    Boolean: the value is above AlarmAbove
//       └── AlarmAbove    Double, writable: the same as the app's setting
//
// Settings (on the app's settings page, or with cam.sh set):
//   Center, Min, Max      x,y of the gauge's center, lowest and highest
//                         marks, in percent of the picture
//   Clockwise             yes if the needle goes clockwise from Min to Max
//   MinValue, MaxValue    the values at the Min and Max marks
//   Unit                  the unit's UNECE code: BAR, KPA, CEL, P1 (percent) ...
//   AlarmAbove            AboveAlarm is true above this value
//   Port                  the OPC UA server's TCP port, 4840 by default
//   Camera                which view to look at: 1, or a view area such as 2

#include <algorithm>
#include <axsdk/axparameter.h>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <glib-unix.h>
#include <glib.h>
#include <mutex>
#include <open62541/plugin/log.h>
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <syslog.h>
#include <vdo-buffer.h>
#include <vdo-channel.h>
#include <vdo-error.h>
#include <vdo-map.h>
#include <vdo-stream.h>
#include <vector>

#define APP_NAME "ind_gauge"
#define NAMESPACE "https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial"
#define UNITS_NAMESPACE "http://www.opcfoundation.org/UA/units/un/cefact"
#define WIDTH 640
#define HEIGHT 360
#define FPS 5
#define WINDOW FPS  // the value is the middle reading of the last second
// The needle is looked for between these parts of the radius: outside the
// hub in the middle, and inside the numbers and marks at the edge.
#define RAY_FROM 0.25
#define RAY_TO 0.65
#define RAY_POINTS 30
#define MIN_DARK 0.7    // at least this part of the ray must be dark to count as the needle
#define PAST_END 15     // degrees past both ends of the scale to look for the needle
#define OFF_SCALE 0.03  // further past an end than this part of the scale is off the scale

// Where the gauge is in the picture, in percent. Shared by the main loop,
// which reads the settings, and the video thread, which reads the gauge.
struct Geometry {
    cv::Point2d center{50, 50}, min{35, 70}, max{65, 70};
    bool clockwise = true;
};

class Place {
  public:
    void set(const Geometry& g) {
        std::lock_guard<std::mutex> lock(mutex_);
        geometry_ = g;
    }
    Geometry get() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return geometry_;
    }

  private:
    mutable std::mutex mutex_;
    Geometry geometry_;
};

// What one frame shows.
struct Reading {
    gint64 time      = 0;  // microseconds since 1970
    bool found       = false;
    double fraction  = 0;  // 0 at the Min mark, 1 at the Max mark; a little below 0 or above 1 is past the ends
    double dark_part = 0;  // how much of the best ray was dark
};

struct App {
    AXParameter* params = nullptr;
    UA_Server* server   = nullptr;
    UA_Logger logger{};
    UA_UInt16 ns     = 0;
    int port         = 0;
    unsigned camera  = 1;
    double min_value = 0, max_value = 10, alarm_above = 8;
    std::string unit = "BAR";
    Place place;
    std::deque<Reading> history;  // the last WINDOW readings, oldest first
    double value         = 0;
    bool above           = false;
    UA_StatusCode status = UA_STATUSCODE_BADWAITINGFORINITIALDATA;
    gint64 time          = 0;
    int side             = 0;  // -1 past the lowest end of the scale, 1 past the highest
    double logged_value  = NAN;
    gint64 last_frame    = 0;
    GMainLoop* loop      = nullptr;
    GThread* video       = nullptr;
    gint stopping        = 0;
    gint apply_pending   = 0;
};

// open62541's helpers take char*, but don't change it.
static char* text(const char* s) {
    return const_cast<char*>(s);
}

static UA_NodeId node(App& app, const std::string& name) {
    return UA_NODEID_STRING(app.ns, text(name.c_str()));
}

// --------------------------------------------------------- reading the gauge

// The direction from `from` to `to`, in degrees: 0 is right, 90 is down
// (the picture's y grows downwards), so the angle grows clockwise.
static double angle_of(cv::Point2d from, cv::Point2d to) {
    return std::atan2(to.y - from.y, to.x - from.x) * 180 / CV_PI;
}

// Find the needle, as in OpenCV lesson 3. The one change: it also looks a
// little past both ends of the scale, and says so, instead of stopping at the
// ends: a gauge past its scale is worth knowing about.
static Reading read_gauge(const cv::Mat& gray, cv::Point2d c, cv::Point2d lo, cv::Point2d hi, bool clockwise) {
    Reading r;
    double radius = (cv::norm(lo - c) + cv::norm(hi - c)) / 2;
    if (radius < 10) {
        return r;
    }

    // 1. Cut out the gauge, and smooth it a little against noise.
    cv::Rect box(c.x - radius, c.y - radius, 2 * radius + 1, 2 * radius + 1);
    box &= cv::Rect(0, 0, gray.cols, gray.rows);
    if (box.width < 3 || box.height < 3) {
        return r;  // the gauge is outside the picture
    }
    cv::Mat gauge;
    cv::GaussianBlur(gray(box), gauge, cv::Size(5, 5), 0);

    // 2. Mark the dark parts: a pixel becomes white (255) when it is darker
    //    than the pixels around it, which keeps working when the light changes.
    int block = std::max(11, static_cast<int>(radius / 2) | 1);  // odd, and wider than the needle
    cv::Mat dark;
    cv::adaptiveThreshold(gauge, dark, 255, cv::ADAPTIVE_THRESH_MEAN_C, cv::THRESH_BINARY_INV, block, 10);

    // 3. Walk from the Min mark to the Max mark, half a degree at a time, and
    //    count the dark points on a ray from the center. The needle is the
    //    ray that is dark nearly all the way.
    cv::Point2d center = c - cv::Point2d(box.x, box.y);
    double start       = angle_of(c, lo);
    double direction   = clockwise ? 1 : -1;
    double sweep       = std::fmod(direction * (angle_of(c, hi) - start) + 720, 360);
    if (sweep < 1) {
        sweep = 360;
    }
    double past       = std::min<double>(PAST_END, (360 - sweep) / 2);  // never so far that the two ends meet
    int best          = 0;
    double first_best = 0, last_best = 0;
    bool in_best_run = false;
    for (double t = -past; t <= sweep + past; t += 0.5) {
        double a  = (start + direction * t) * CV_PI / 180;
        int count = 0;
        for (int i = 0; i < RAY_POINTS; i++) {
            double d = radius * (RAY_FROM + (RAY_TO - RAY_FROM) * i / (RAY_POINTS - 1));
            int x    = cvRound(center.x + d * std::cos(a));
            int y    = cvRound(center.y + d * std::sin(a));
            if (x >= 0 && y >= 0 && x < dark.cols && y < dark.rows && dark.at<uchar>(y, x)) {
                count++;
            }
        }
        // A wide needle gives several best rays side by side: use the middle.
        if (count > best) {
            best       = count;
            first_best = last_best = t;
            in_best_run            = true;
        } else if (count == best && in_best_run) {
            last_best = t;
        } else {
            in_best_run = false;
        }
    }
    r.dark_part = static_cast<double>(best) / RAY_POINTS;
    r.found     = r.dark_part >= MIN_DARK;
    r.fraction  = (first_best + last_best) / 2 / sweep;
    return r;
}

static gboolean on_reading(gpointer data);
static gboolean on_video_gone(gpointer data);

struct Delivery {
    App* app;
    Reading reading;
};

// VDO gives the sizes the camera offers. Ask for the smallest one at least
// WIDTH x HEIGHT, in the same 16:9 shape: asked for a size it doesn't offer,
// a camera may give a much bigger one, such as 1920x1080, which takes longer
// to look at. If the camera lists no sizes, ask for WIDTH x HEIGHT.
static VdoPair32u choose_size(unsigned channel) {
    VdoPair32u size          = {.w = WIDTH, .h = HEIGHT};
    g_autoptr(GError) error  = nullptr;
    g_autoptr(VdoChannel) ch = vdo_channel_get(channel, &error);
    g_autoptr(VdoMap) filter = vdo_map_new();
    vdo_map_set_uint32(filter, "format", VDO_FORMAT_YUV);
    vdo_map_set_string(filter, "subformat", "NV12");
    vdo_map_set_string(filter, "aspect_ratio", "16:9");
    VdoResolutionSet* set = ch ? vdo_channel_get_resolutions(ch, filter, &error) : nullptr;
    if (!set) {
        syslog(LOG_WARNING, "Could not list the camera's sizes (%s); asking for %dx%d", error->message, WIDTH, HEIGHT);
        return size;
    }
    guint best = 0;  // the smallest area that fits, in pixels
    for (gsize i = 0; i < set->count; i++) {
        VdoResolution r = set->resolutions[i];
        if (r.width >= WIDTH && r.height >= HEIGHT && (best == 0 || r.width * r.height < best)) {
            best   = r.width * r.height;
            size.w = r.width;
            size.h = r.height;
        }
    }
    if (best == 0) {
        // Some cameras list no 16:9 sizes, such as the AXIS Q1961-TE thermal
        // camera, but still give frames of the size asked for.
        syslog(LOG_INFO, "The camera lists no 16:9 size from %dx%d; asking for %dx%d", WIDTH, HEIGHT, WIDTH, HEIGHT);
    } else {
        syslog(LOG_INFO, "The camera offers %zu sizes in 16:9; the smallest from %dx%d is %ux%u", set->count, WIDTH,
               HEIGHT, size.w, size.h);
    }
    g_free(set);
    return size;
}

// The video thread, as in lesson 4: it waits for frames, reads the gauge and
// hands the reading to the main loop. It never touches the OPC UA server.
static gpointer watch_video(gpointer data) {
    App& app      = *static_cast<App*>(data);
    GError* error = nullptr;

    VdoMap* settings = vdo_map_new();
    vdo_map_set_uint32(settings, "channel", app.camera);
    VdoPair32u resolution = choose_size(app.camera);
    vdo_map_set_uint32(settings, "format", VDO_FORMAT_YUV);
    vdo_map_set_string(settings, "subformat", "NV12");
    vdo_map_set_pair32u(settings, "resolution", resolution);
    vdo_map_set_double(settings, "framerate", FPS);
    VdoStream* stream = vdo_stream_new(settings, nullptr, &error);
    g_object_unref(settings);
    VdoMap* info = stream ? vdo_stream_get_info(stream, &error) : nullptr;
    if (!info || !vdo_stream_start(stream, &error)) {
        syslog(LOG_ERR, "Could not start the video: %s", error ? error->message : "unknown error");
        g_clear_error(&error);
        g_idle_add(on_video_gone, &app);
        if (info) {
            g_object_unref(info);
        }
        if (stream) {
            g_object_unref(stream);
        }
        return nullptr;
    }
    const int width  = vdo_map_get_uint32(info, "width", WIDTH);
    const int height = vdo_map_get_uint32(info, "height", HEIGHT);
    const int pitch  = vdo_map_get_uint32(info, "pitch", width);
    g_object_unref(info);
    syslog(LOG_INFO, "Camera %u, frames: %dx%d NV12", app.camera, width, height);
    gchar* frame_size = g_strdup_printf("%dx%d", width, height);
    ax_parameter_set(app.params, "FrameSize", frame_size, TRUE, nullptr);  // for the settings page
    g_free(frame_size);

    while (!g_atomic_int_get(&app.stopping)) {
        VdoBuffer* buffer = vdo_stream_get_buffer(stream, &error);
        if (!buffer) {
            if (g_error_matches(error, VDO_ERROR, VDO_ERROR_NO_DATA)) {
                g_clear_error(&error);
                continue;
            }
            syslog(LOG_WARNING, "The video stopped: %s", error->message);
            g_clear_error(&error);
            g_idle_add(on_video_gone, &app);
            break;
        }
        // The gauge needs no color: the Y plane is the gray picture.
        cv::Mat gray(height, width, CV_8UC1, vdo_buffer_get_data(buffer), pitch);
        Geometry g  = app.place.get();
        auto pixels = [&](cv::Point2d p) { return cv::Point2d(p.x * width / 100, p.y * height / 100); };
        auto* delivery =
            new Delivery{&app, read_gauge(gray, pixels(g.center), pixels(g.min), pixels(g.max), g.clockwise)};
        delivery->reading.time = g_get_real_time();
        vdo_stream_buffer_unref(stream, &buffer, nullptr);
        g_idle_add(on_reading, delivery);
    }
    vdo_stream_stop(stream);
    g_object_unref(stream);
    return nullptr;
}

// ----------------------------------------------------------- OPC UA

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

// A value with its status and the time it was seen, as in lesson 4.
static void publish(App& app, const std::string& name, const UA_DataType* type, const void* value, UA_StatusCode status,
                    gint64 time) {
    UA_DataValue dv;
    UA_DataValue_init(&dv);
    UA_Variant_setScalar(&dv.value, const_cast<void*>(value), type);
    dv.hasValue           = true;
    dv.status             = status;
    dv.hasStatus          = true;
    dv.sourceTimestamp    = time * UA_DATETIME_USEC + UA_DATETIME_UNIX_EPOCH;
    dv.hasSourceTimestamp = true;
    UA_Server_writeDataValue(app.server, node(app, name), dv);  // copies the value
}

// Write a property of a variable, such as Value's EURange: it's found by its
// name, the way a client finds it. Properties describe the value, so clients
// may only read them; the EURange the server adds is writable otherwise.
static void write_property(App& app, const std::string& variable, const char* property, const void* value,
                           const UA_DataType* type) {
    UA_QualifiedName name       = UA_QUALIFIEDNAME(0, text(property));
    UA_BrowsePathResult browsed = UA_Server_browseSimplifiedBrowsePath(app.server, node(app, variable), 1, &name);
    if (browsed.statusCode == UA_STATUSCODE_GOOD && browsed.targetsSize > 0) {
        UA_NodeId id = browsed.targets[0].targetId.nodeId;
        UA_Variant v;
        UA_Variant_setScalar(&v, const_cast<void*>(value), type);
        UA_Server_writeValue(app.server, id, v);
        UA_Server_writeAccessLevel(app.server, id, UA_ACCESSLEVELMASK_READ);
    }
    UA_BrowsePathResult_clear(&browsed);
}

// Units, as OPC UA says to write them: the UN/CEFACT (UNECE) code of the
// unit, turned into a number one letter at a time, so "CEL" (degree Celsius)
// is 0x43454C. Any code works; these just get a short name to show.
struct Unit {
    const char* code;
    const char* symbol;
    const char* name;
};
static const Unit UNITS[] = {
    {"BAR", "bar", "bar"},
    {"MBR", "mbar", "millibar"},
    {"KPA", "kPa", "kilopascal"},
    {"MPA", "MPa", "megapascal"},
    {"PS", "psi", "pound-force per square inch"},
    {"CEL", "°C", "degree Celsius"},
    {"FAH", "°F", "degree Fahrenheit"},
    {"KEL", "K", "kelvin"},
    {"P1", "%", "percent"},
    {"VLT", "V", "volt"},
    {"AMP", "A", "ampere"},
    {"L2", "l/min", "litre per minute"},
    {"MQH", "m³/h", "cubic metre per hour"},
    {"RPM", "r/min", "revolutions per minute"},
};

static UA_Int32 unit_id(const std::string& code) {
    if (code.empty() || code.size() > 3) {
        return -1;  // not a UNECE code: OPC UA's "no unit id"
    }
    UA_Int32 id = 0;
    for (char c : code) {
        id = id << 8 | static_cast<unsigned char>(c);
    }
    return id;
}

static const Unit* known_unit(const std::string& code) {
    for (const Unit& u : UNITS) {
        if (code == u.code) {
            return &u;
        }
    }
    return nullptr;
}

static const char* unit_symbol(const std::string& code) {
    const Unit* u = known_unit(code);
    return u ? u->symbol : code.c_str();
}

static void describe_scale(App& app) {
    UA_Range range = {app.min_value, app.max_value};
    write_property(app, "Value", "EURange", &range, &UA_TYPES[UA_TYPES_RANGE]);

    const Unit* known = known_unit(app.unit);
    UA_EUInformation unit;
    UA_EUInformation_init(&unit);
    unit.namespaceUri = UA_STRING(text(UNITS_NAMESPACE));
    unit.unitId       = unit_id(app.unit);
    unit.displayName  = UA_LOCALIZEDTEXT(text("en-US"), text(unit_symbol(app.unit)));
    unit.description  = UA_LOCALIZEDTEXT(text("en-US"), text(known ? known->name : ""));
    write_property(app, "Value", "EngineeringUnits", &unit, &UA_TYPES[UA_TYPES_EUINFORMATION]);
}

// AlarmAbove reads and writes the app's own value, as TooHotAbove does in
// lesson 3: a client's write is checked, and saved as the setting.
static UA_StatusCode read_alarm(UA_Server*, const UA_NodeId*, void*, const UA_NodeId*, void* context, UA_Boolean,
                                const UA_NumericRange*, UA_DataValue* value) {
    App& app        = *static_cast<App*>(context);
    UA_Double limit = app.alarm_above;
    UA_Variant_setScalarCopy(&value->value, &limit, &UA_TYPES[UA_TYPES_DOUBLE]);
    value->hasValue = true;
    return UA_STATUSCODE_GOOD;
}

static UA_StatusCode write_alarm(UA_Server*, const UA_NodeId*, void*, const UA_NodeId*, void* context,
                                 const UA_NumericRange*, const UA_DataValue* value) {
    App& app = *static_cast<App*>(context);
    if (!value->hasValue || !UA_Variant_hasScalarType(&value->value, &UA_TYPES[UA_TYPES_DOUBLE])) {
        return UA_STATUSCODE_BADTYPEMISMATCH;
    }
    UA_Double limit = *static_cast<UA_Double*>(value->value.data);
    if (!(limit >= app.min_value && limit <= app.max_value)) {
        return UA_STATUSCODE_BADOUTOFRANGE;  // on the gauge's scale only
    }
    char setting[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_dtostr(setting, sizeof(setting), limit);  // with a dot, whatever the language
    ax_parameter_set(app.params, "AlarmAbove", setting, TRUE, nullptr);
    app.alarm_above = limit;
    syslog(LOG_INFO, "AlarmAbove set to %g %s by an OPC UA client", limit, unit_symbol(app.unit));
    return UA_STATUSCODE_GOOD;
}

static void add_variable(App& app, const std::string& name, const char* description, const UA_DataType* type,
                         const void* value, UA_UInt32 type_definition = UA_NS0ID_BASEDATAVARIABLETYPE,
                         bool writable = false) {
    UA_VariableAttributes attributes = UA_VariableAttributes_default;
    attributes.displayName           = UA_LOCALIZEDTEXT(text("en-US"), text(name.c_str()));
    attributes.description           = UA_LOCALIZEDTEXT(text("en-US"), text(description));
    attributes.dataType              = type->typeId;
    attributes.valueRank             = UA_VALUERANK_SCALAR;
    attributes.accessLevel =
        UA_ACCESSLEVELMASK_READ | (writable ? UA_ACCESSLEVELMASK_WRITE | UA_ACCESSLEVELMASK_TIMESTAMPWRITE : 0);
    UA_Variant_setScalar(&attributes.value, const_cast<void*>(value), type);
    UA_Server_addVariableNode(app.server, node(app, name), node(app, "Gauge"),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT), UA_QUALIFIEDNAME(app.ns, text(name.c_str())),
                              UA_NODEID_NUMERIC(0, type_definition), attributes, nullptr, nullptr);
}

static void add_nodes(App& app) {
    app.ns = UA_Server_addNamespace(app.server, NAMESPACE);

    UA_ObjectAttributes gauge = UA_ObjectAttributes_default;
    gauge.displayName         = UA_LOCALIZEDTEXT(text("en-US"), text("Gauge"));
    gauge.description         = UA_LOCALIZEDTEXT(text("en-US"), text("A dial gauge, as the camera reads it"));
    UA_Server_addObjectNode(app.server, node(app, "Gauge"), UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(app.ns, text("Gauge")),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE), gauge, nullptr, nullptr);

    // Value is a standard AnalogItemType: the server adds its EURange
    // property with it. EngineeringUnits is optional in the type, so the app
    // adds it, as a property of Value.
    UA_Double zero = 0;
    UA_Boolean no  = false;
    add_variable(app, "Value", "The gauge's reading; EURange is its scale, EngineeringUnits its unit",
                 &UA_TYPES[UA_TYPES_DOUBLE], &zero, UA_NS0ID_ANALOGITEMTYPE);
    UA_EUInformation none;
    UA_EUInformation_init(&none);
    UA_VariableAttributes units = UA_VariableAttributes_default;
    units.displayName           = UA_LOCALIZEDTEXT(text("en-US"), text("EngineeringUnits"));
    units.dataType              = UA_TYPES[UA_TYPES_EUINFORMATION].typeId;
    units.valueRank             = UA_VALUERANK_SCALAR;
    UA_Variant_setScalar(&units.value, &none, &UA_TYPES[UA_TYPES_EUINFORMATION]);
    // A number in the app's namespace; 0 lets the server choose it.
    UA_Server_addVariableNode(app.server, UA_NODEID_NUMERIC(app.ns, 0), node(app, "Value"),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_HASPROPERTY), UA_QUALIFIEDNAME(0, text("EngineeringUnits")),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_PROPERTYTYPE), units, nullptr, nullptr);
    describe_scale(app);

    add_variable(app, "AboveAlarm", "True while the value is above AlarmAbove", &UA_TYPES[UA_TYPES_BOOLEAN], &no);
    UA_Double limit = app.alarm_above;
    add_variable(app, "AlarmAbove", "The alarm limit, on the gauge's scale; the app's setting",
                 &UA_TYPES[UA_TYPES_DOUBLE], &limit, UA_NS0ID_BASEDATAVARIABLETYPE, true);
    UA_Server_setNodeContext(app.server, node(app, "AlarmAbove"), &app);
    UA_CallbackValueSource source = {read_alarm, write_alarm};
    UA_Server_setVariableNode_callbackValueSource(app.server, node(app, "AlarmAbove"), source);
}

static void publish_value(App& app) {
    UA_Double value  = app.value;
    UA_Boolean above = app.above;
    publish(app, "Value", &UA_TYPES[UA_TYPES_DOUBLE], &value, app.status, app.time);
    publish(app, "AboveAlarm", &UA_TYPES[UA_TYPES_BOOLEAN], &above, app.status, app.time);
}

static gboolean on_iterate(gpointer data) {
    App& app = *static_cast<App*>(data);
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

static void start_server(App& app, int port) {
    stop_server(app);
    UA_ServerConfig config;
    memset(&config, 0, sizeof(config));
    config.logging = &app.logger;
    UA_ServerConfig_setMinimal(&config, static_cast<UA_UInt16>(port), nullptr);
    app.server = UA_Server_newWithConfig(&config);
    add_nodes(app);
    UA_StatusCode status = UA_Server_run_startup(app.server);
    if (status != UA_STATUSCODE_GOOD) {
        // As in lesson 3: keep running, so a new Port fixes it.
        syslog(LOG_ERR, "Could not start the OPC UA server on port %d: %s. Set Port to another number.", port,
               UA_StatusCode_name(status));
        UA_Server_delete(app.server);
        app.server = nullptr;
        app.port   = 0;
        return;
    }
    app.port = port;
    publish_value(app);
    syslog(LOG_INFO, "OPC UA server at opc.tcp://<camera>:%d, namespace %s", port, NAMESPACE);
}

// ------------------------------------------------------ on the main loop

static const char* status_word(UA_StatusCode status) {
    if (status == UA_STATUSCODE_GOOD) {
        return "good";
    }
    return UA_StatusCode_isUncertain(status) ? "uncertain" : "bad";
}

// From the last second of readings: the value and how sure the app is.
static void decide(App& app) {
    std::vector<double> found;
    double darkest = 0;
    for (const Reading& r : app.history) {
        if (r.found) {
            found.push_back(r.fraction);
        } else {
            darkest = std::max(darkest, r.dark_part);
        }
    }
    app.time = app.history.back().time;
    if (app.history.size() < WINDOW) {
        return;  // BadWaitingForInitialData, for the first second
    }
    UA_StatusCode before = app.status;
    if (found.size() * 2 <= app.history.size()) {
        // No needle in most frames: something is in the way, or the three
        // points are wrong. Keep the last value, and say it's old.
        bool had_value = before != UA_STATUSCODE_BADWAITINGFORINITIALDATA && before != UA_STATUSCODE_BADNODATA;
        app.status     = had_value ? UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE : UA_STATUSCODE_BADNODATA;
        if (app.status != before) {
            syslog(LOG_WARNING, "No needle found (best ray %.0f%% dark): check the three points", darkest * 100);
        }
        return;
    }
    // The middle reading: one frame caught mid-move, or a shadow, doesn't
    // move it, as it would move an average.
    std::nth_element(found.begin(), found.begin() + found.size() / 2, found.end());
    double fraction = found[found.size() / 2];

    // Past the end of the scale: the value is still the best guess, but the
    // gauge's marks don't go that far, so OPC UA has a status for it.
    int side = fraction < -OFF_SCALE ? -1 : fraction > 1 + OFF_SCALE ? 1 : 0;
    if (side == 0) {
        fraction = std::clamp(fraction, 0.0, 1.0);
    }
    // Round to about a thousandth of the scale, as close as a camera reads a
    // gauge, so a value that doesn't change isn't sent to subscribers again.
    // In decimal steps (0.1 on a scale of 100), so 30.7 stays 30.7.
    double span  = app.max_value - app.min_value;
    double scale = std::pow(10, -std::floor(std::log10(span / 1000)));
    app.value    = std::round((app.min_value + fraction * span) * scale) / scale;
    app.status   = side ? UA_STATUSCODE_UNCERTAINENGINEERINGUNITSEXCEEDED : UA_STATUSCODE_GOOD;
    bool above   = app.value > app.alarm_above;
    if (above != app.above) {
        syslog(LOG_INFO, "%s the alarm limit: %g %s (AlarmAbove %g)", above ? "Above" : "Back below", app.value,
               unit_symbol(app.unit), app.alarm_above);
    }
    app.above = above;
    if (side && side != app.side) {
        syslog(LOG_WARNING, "The needle is past the %s end of the scale", side < 0 ? "lowest" : "highest");
    }
    app.side = side;
}

static gboolean on_reading(gpointer data) {
    auto* delivery = static_cast<Delivery*>(data);
    App& app       = *delivery->app;
    app.history.push_back(delivery->reading);
    if (app.history.size() > WINDOW) {
        app.history.pop_front();
    }
    app.last_frame       = g_get_monotonic_time();
    UA_StatusCode before = app.status;
    decide(app);
    // Log a new status, or a value that moved by 2% of the scale: enough to
    // follow the needle on the settings page, without a line every frame.
    if (status_word(app.status) != status_word(before) ||
        (app.status == UA_STATUSCODE_GOOD &&
         !(std::abs(app.value - app.logged_value) < std::abs(app.max_value - app.min_value) * 0.02))) {
        syslog(LOG_INFO, "Gauge: %g %s (%s)", app.value, unit_symbol(app.unit), status_word(app.status));
        app.logged_value = app.value;
    }
    if (app.server) {
        publish_value(app);
    }
    delete delivery;
    return G_SOURCE_REMOVE;
}

// No frames for 3 seconds: the value is no longer what the camera sees.
static gboolean on_check_video(gpointer data) {
    App& app = *static_cast<App*>(data);
    if (app.last_frame && g_get_monotonic_time() - app.last_frame > 3 * G_USEC_PER_SEC &&
        app.status != UA_STATUSCODE_BADSENSORFAILURE) {
        app.status = UA_STATUSCODE_BADSENSORFAILURE;
        app.time   = g_get_real_time();
        syslog(LOG_WARNING, "No frames for 3 seconds: the value is marked bad");
        if (app.server) {
            publish_value(app);
        }
    }
    return G_SOURCE_CONTINUE;
}

static gboolean on_video_gone(gpointer data) {
    // The camera restarts the app (runMode respawn), with a new stream.
    App& app = *static_cast<App*>(data);
    g_main_loop_quit(app.loop);
    return G_SOURCE_REMOVE;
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

// "50,50" (percent) to a point.
static cv::Point2d read_point(App& app, const char* name, cv::Point2d fallback) {
    std::string setting = read_text(app, name, "");
    double x, y;
    if (sscanf(setting.c_str(), "%lf,%lf", &x, &y) != 2) {
        syslog(LOG_WARNING, "%s '%s' is not x,y; using %g,%g", name, setting.c_str(), fallback.x, fallback.y);
        return fallback;
    }
    return cv::Point2d(x, y);
}

static gboolean apply_settings(gpointer data) {
    App& app = *static_cast<App*>(data);
    g_atomic_int_set(&app.apply_pending, 0);

    unsigned camera = CLAMP(atoi(read_text(app, "Camera", "1").c_str()), 1, 8);
    if (app.video && camera != app.camera) {
        syslog(LOG_INFO, "Camera changed, restarting");
        g_main_loop_quit(app.loop);
        return G_SOURCE_REMOVE;
    }
    app.camera = camera;

    Geometry g;
    g.center    = read_point(app, "Center", g.center);
    g.min       = read_point(app, "Min", g.min);
    g.max       = read_point(app, "Max", g.max);
    g.clockwise = read_text(app, "Clockwise", "yes") == "yes";
    app.place.set(g);
    app.history.clear();  // the old readings were of another place, maybe

    double min_value = g_ascii_strtod(read_text(app, "MinValue", "0").c_str(), nullptr);
    double max_value = g_ascii_strtod(read_text(app, "MaxValue", "10").c_str(), nullptr);
    if (max_value > min_value) {
        app.min_value = min_value;
        app.max_value = max_value;
    } else {
        syslog(LOG_WARNING, "MaxValue (%g) must be above MinValue (%g); keeping %g to %g", max_value, min_value,
               app.min_value, app.max_value);
    }
    std::string unit = read_text(app, "Unit", "BAR");
    unit.erase(std::remove_if(unit.begin(), unit.end(), [](unsigned char c) { return std::isspace(c); }), unit.end());
    std::transform(unit.begin(), unit.end(), unit.begin(), [](unsigned char c) { return std::toupper(c); });
    if (unit_id(unit) < 0) {
        syslog(LOG_WARNING, "Unit '%s' is not a UNECE code, such as BAR, KPA or CEL", unit.c_str());
    }
    app.unit        = unit;
    app.alarm_above = g_ascii_strtod(read_text(app, "AlarmAbove", "8").c_str(), nullptr);

    int port = CLAMP(atoi(read_text(app, "Port", "4840").c_str()), 1024, 65535);
    if (port != app.port) {
        start_server(app, port);
    } else if (app.server) {
        describe_scale(app);  // in place: connected clients stay connected
    }
    syslog(LOG_INFO, "Scale %g to %g %s, %s; alarm above %g", app.min_value, app.max_value, unit_symbol(app.unit),
           g.clockwise ? "clockwise" : "counterclockwise", app.alarm_above);
    return G_SOURCE_REMOVE;
}

static void on_param_changed(const gchar* name, const gchar*, gpointer data) {
    App& app = *static_cast<App*>(data);
    if (g_str_has_suffix(name, "FrameSize")) {
        return;  // the app's own note for the settings page
    }
    if (g_atomic_int_compare_and_exchange(&app.apply_pending, 0, 1)) {
        g_timeout_add(300, apply_settings, &app);
    }
}

static gboolean on_signal(gpointer data) {
    g_main_loop_quit(static_cast<App*>(data)->loop);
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
    for (const char* name :
         {"Port", "Camera", "Center", "Min", "Max", "Clockwise", "MinValue", "MaxValue", "Unit", "AlarmAbove"}) {
        ax_parameter_register_callback(app.params, name, on_param_changed, &app, nullptr);
    }
    app.loop = g_main_loop_new(nullptr, FALSE);
    apply_settings(&app);
    app.video = g_thread_new("video", watch_video, &app);

    g_timeout_add(50, on_iterate, &app);
    g_timeout_add_seconds(1, on_check_video, &app);
    g_unix_signal_add(SIGTERM, on_signal, &app);
    g_unix_signal_add(SIGINT, on_signal, &app);
    g_main_loop_run(app.loop);

    g_atomic_int_set(&app.stopping, 1);
    g_thread_join(app.video);  // it stops after its next frame
    stop_server(app);
    ax_parameter_free(app.params);
    g_main_loop_unref(app.loop);
    syslog(LOG_INFO, "Stopped");
    return EXIT_SUCCESS;
}
