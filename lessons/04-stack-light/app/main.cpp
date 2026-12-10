// Industrial 4: a stack light, read by the camera, as OPC UA values.
//
// A stack light is the tower of lamps on a machine: green runs, amber waits,
// red stopped. The camera watches one, and tells the plant which lamp is lit,
// steady or blinking, over OPC UA, with a status that says how sure it is.
//
//   Objects
//   └── StackLight
//       ├── State         MultiStateDiscrete: 0 off, 1 the first lamp, ...
//       ├── StateName     String: "off", or the lit lamp's name
//       ├── Blinking      Boolean
//       ├── ColorMatches  Boolean: the lit lamp's color fits its name
//       └── Contrast      Double: how much brighter the lit lamp is
//
// Settings (on the app's settings page, or with cam.sh set):
//   Lamps        each lamp's box, left,top,width,height in percent of the
//                picture, top lamp first, separated by ";"
//   Names        the lamps' names, top first: red,amber,green
//   MinContrast  how many times brighter than the others a lit lamp is
//   Port         the OPC UA server's TCP port, 4840 by default
//   Camera       which view to look at: 1, or a view area such as 2

#include <algorithm>
#include <axsdk/axparameter.h>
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
#include <sstream>
#include <string>
#include <syslog.h>
#include <vdo-buffer.h>
#include <vdo-channel.h>
#include <vdo-error.h>
#include <vdo-map.h>
#include <vdo-stream.h>
#include <vector>

#define APP_NAME "ind_light"
#define NAMESPACE "https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial"
#define WIDTH 640
#define HEIGHT 360
#define FPS 5
#define WINDOW (4 * FPS)  // the frames the app decides from: 4 seconds, enough for a slow blink
#define MAX_LAMPS 6

// What one frame shows: each lamp's brightness and color.
struct Sample {
    gint64 time;                     // when the app got the frame, microseconds since 1970
    std::vector<double> brightness;  // 0 to 255, the brightest of red, green and blue
    std::vector<double> hue;         // 0 to 360 degrees
    std::vector<bool> clipped;       // two of red, green and blue at the top: the color is lost
    bool gray = false;               // no lamp has any color: the camera is in night mode, black and white
};

// The lamps' boxes, shared by the main loop, which reads the settings, and
// the video thread, which measures them.
class Lamps {
  public:
    void set(const std::vector<cv::Rect2d>& boxes) {
        std::lock_guard<std::mutex> lock(mutex_);
        boxes_ = boxes;
    }
    std::vector<cv::Rect2d> get() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return boxes_;
    }

  private:
    mutable std::mutex mutex_;
    std::vector<cv::Rect2d> boxes_;  // in percent of the picture
};

// What the app has decided.
struct Decision {
    int lamp             = -1;  // the lit lamp, from 0; -1 for off
    bool blinking        = false;
    bool color_ok        = true;
    bool gray            = false;  // the picture had no color
    double contrast      = 0;
    UA_StatusCode status = UA_STATUSCODE_BADWAITINGFORINITIALDATA;
    gint64 time          = 0;
};

struct App {
    AXParameter* params = nullptr;
    UA_Server* server   = nullptr;
    UA_Logger logger{};
    UA_UInt16 ns    = 0;
    int port        = 0;
    unsigned camera = 1;
    std::vector<std::string> names;
    double min_contrast = 1.5;
    Lamps lamps;
    std::deque<Sample> history;  // the last WINDOW frames, oldest first
    Decision decided;
    gint64 last_frame  = 0;
    GMainLoop* loop    = nullptr;
    GThread* video     = nullptr;
    gint stopping      = 0;
    gint apply_pending = 0;
};

// open62541's helpers take char*, but don't change it.
static char* text(const char* s) {
    return const_cast<char*>(s);
}

static UA_NodeId node(App& app, const std::string& name) {
    return UA_NODEID_STRING(app.ns, text(name.c_str()));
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

// --------------------------------------------------------- the video thread

// The brightness and hue of a lamp's box. Only the box is turned into color.
static void measure(const cv::Mat& gray, const cv::Mat& uv, cv::Rect box, double* brightness, double* hue,
                    double* saturation, bool* clipped) {
    box.x &= ~1;  // even corners: each U, V pair covers 2x2 pixels
    box.y &= ~1;
    box.width &= ~1;
    box.height &= ~1;
    cv::Mat bgr;
    cv::cvtColorTwoPlane(gray(box), uv(cv::Rect(box.x / 2, box.y / 2, box.width / 2, box.height / 2)), bgr,
                         cv::COLOR_YUV2BGR_NV12);
    cv::Scalar mean = cv::mean(bgr);
    *brightness     = std::max({mean[0], mean[1], mean[2]});

    // Pixels too bright for the camera: when two of a pixel's channels reach
    // the top, a red lamp looks yellow there, and any lamp white. One alone
    // keeps the hue. The color is taken from the other pixels; with most of
    // the lamp clipped, it can't be told.
    std::vector<cv::Mat> channels;
    cv::split(bgr, channels);
    cv::Mat high     = (channels[0] >= 250) / 255 + (channels[1] >= 250) / 255 + (channels[2] >= 250) / 255;
    cv::Mat fine     = high < 2;  // 255 where the pixel isn't clipped
    *clipped         = cv::countNonZero(fine) < static_cast<int>(bgr.total()) / 2;
    cv::Scalar color = cv::countNonZero(fine) ? cv::mean(bgr, fine) : mean;

    // The color as hue, saturation and value; OpenCV gives the hue in degrees
    // for a picture of floats.
    cv::Mat3f pixel(1, 1, cv::Vec3f(color[0] / 255, color[1] / 255, color[2] / 255));
    cv::Mat3f hsv;
    cv::cvtColor(pixel, hsv, cv::COLOR_BGR2HSV);
    *hue        = hsv(0, 0)[0];
    *saturation = hsv(0, 0)[1];  // 0 is gray, 1 a pure color
}

struct Delivery {
    App* app;
    Sample sample;
};

static gboolean on_sample(gpointer data);
static gboolean on_video_gone(gpointer data);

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

// The video thread: it waits for frames, which blocks, so it has a thread of
// its own, as lesson 2's PLC poller does. It measures each lamp and hands
// the numbers to the main loop; it never touches the OPC UA server.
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
        uint8_t* pixels = static_cast<uint8_t*>(vdo_buffer_get_data(buffer));
        cv::Mat gray(height, width, CV_8UC1, pixels, pitch);
        cv::Mat uv(height / 2, width / 2, CV_8UC2, pixels + static_cast<size_t>(pitch) * height, pitch);

        auto* delivery        = new Delivery{&app, {}};
        delivery->sample.time = g_get_real_time();
        const cv::Rect frame(0, 0, width, height);
        double most_color = 0;
        for (const cv::Rect2d& percent : app.lamps.get()) {
            cv::Rect box(cvRound(percent.x * width / 100), cvRound(percent.y * height / 100),
                         cvRound(percent.width * width / 100), cvRound(percent.height * height / 100));
            box &= frame;  // keep it inside the picture
            double brightness = 0, hue = 0, saturation = 0;
            bool clipped = false;
            if (box.width >= 2 && box.height >= 2) {
                measure(gray, uv, box, &brightness, &hue, &saturation, &clipped);
            }
            most_color = std::max(most_color, saturation);
            delivery->sample.brightness.push_back(brightness);
            delivery->sample.hue.push_back(hue);
            delivery->sample.clipped.push_back(clipped);
        }
        delivery->sample.gray = most_color < 0.05;
        vdo_stream_buffer_unref(stream, &buffer, nullptr);
        g_idle_add(on_sample, delivery);
    }
    vdo_stream_stop(stream);
    g_object_unref(stream);
    return nullptr;
}

// ------------------------------------------------------------- deciding

// The lamp that is clearly brightest in one frame, or -1: none stands out,
// so all are off.
static int lit_lamp(const Sample& s, double min_contrast, double* contrast) {
    *contrast = 0;
    if (s.brightness.size() < 2) {
        return -1;
    }
    int best = 0;
    for (size_t i = 1; i < s.brightness.size(); i++) {
        if (s.brightness[i] > s.brightness[best]) {
            best = static_cast<int>(i);
        }
    }
    double next = 0;
    for (size_t i = 0; i < s.brightness.size(); i++) {
        if (static_cast<int>(i) != best) {
            next = std::max(next, s.brightness[i]);
        }
    }
    *contrast = s.brightness[best] / std::max(next, 1.0);
    return *contrast >= min_contrast ? best : -1;
}

// The hues a lamp of this name may have, as a camera sees it, in degrees; a
// range that goes past 360 starts again at 0. Wide on purpose: a bright red
// lamp looks orange to a camera (around 30 degrees), and the exposure moves it
// more. The check is for a clearly wrong color, such as boxes in the wrong
// order, not for a shade.
struct HueRange {
    const char* name;
    double from, to;
};
static const HueRange HUES[] = {
    {"red", 330, 400},  {"orange", 15, 60}, {"amber", 25, 70}, {"yellow", 40, 80},
    {"green", 75, 170}, {"blue", 180, 260}, {"white", 0, 360},  // white has no hue to check
};

// Does the lamp's color fit its name? Names the app doesn't know always fit.
static bool color_fits(const std::string& name, double hue) {
    for (const HueRange& range : HUES) {
        if (name == range.name) {
            return (hue >= range.from && hue <= range.to) || (hue + 360 >= range.from && hue + 360 <= range.to);
        }
    }
    return true;
}

// From the last 4 seconds of frames: which lamp, steady or blinking.
static Decision decide(App& app) {
    Decision d;
    d.time = app.history.back().time;
    if (app.history.size() < WINDOW) {
        return d;  // BadWaitingForInitialData
    }
    std::vector<int> lit;
    std::vector<int> times_lit(app.names.size(), 0);
    double contrast = 0;
    for (const Sample& s : app.history) {
        lit.push_back(lit_lamp(s, app.min_contrast, &contrast));
        if (lit.back() >= 0) {
            times_lit[lit.back()]++;
        }
    }
    int changes = 0;
    for (size_t i = 1; i < lit.size(); i++) {
        changes += lit[i] != lit[i - 1];
    }
    int lamps_seen = 0, seen = -1;
    for (size_t i = 0; i < times_lit.size(); i++) {
        if (times_lit[i] > 0) {
            lamps_seen++;
            seen = static_cast<int>(i);
        }
    }
    // The last second: all the same?
    bool recent_same = true;
    for (size_t i = lit.size() - FPS; i < lit.size(); i++) {
        recent_same = recent_same && lit[i] == lit.back();
    }

    if (lamps_seen == 1 && changes >= 2) {
        d.lamp     = seen;  // on, off, on: one lamp, blinking
        d.blinking = true;
    } else if (recent_same) {
        d.lamp = lit.back();  // steady for a second: a lamp, or off
    } else {
        // Changing, or unclear: keep what was decided, and say so.
        d        = app.decided;
        d.time   = app.history.back().time;
        d.status = app.decided.status == UA_STATUSCODE_BADWAITINGFORINITIALDATA
                       ? UA_STATUSCODE_BADWAITINGFORINITIALDATA
                       : UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE;
        return d;
    }

    // The color check. Only from frames where the lamp is lit but not
    // clipped (see measure()): a lamp so bright that two of the camera's
    // colors reach the top looks yellow or white, whatever its color. And only from
    // the best-lit of those, within 80% of their best contrast: a frame that
    // catches a blinking lamp half on has a washed-out color. With no such
    // frame, the app can't tell, so it doesn't say the color is wrong.
    if (d.lamp >= 0) {
        std::vector<std::pair<double, double>> seen;  // contrast and hue, in frames the lamp was lit, unclipped
        double best = 0;
        for (size_t i = 0; i < lit.size(); i++) {
            if (lit[i] == d.lamp) {
                double c = 0;
                lit_lamp(app.history[i], app.min_contrast, &c);
                d.contrast = std::max(d.contrast, c);
                if (!app.history[i].clipped[d.lamp]) {
                    seen.emplace_back(c, app.history[i].hue[d.lamp]);
                    best = std::max(best, c);
                }
            }
        }
        double x = 0, y = 0;
        for (const auto& [c, hue] : seen) {
            if (c >= 0.8 * best) {
                x += std::cos(hue * CV_PI / 180);  // hue goes round, so average it as an angle
                y += std::sin(hue * CV_PI / 180);
            }
        }
        double hue = std::fmod(std::atan2(y, x) * 180 / CV_PI + 360, 360);
        d.color_ok = seen.empty() || color_fits(app.names[d.lamp], hue);
        if (!d.color_ok && app.decided.color_ok) {
            syslog(LOG_WARNING, "The %s lamp looks the wrong color (hue %.0f degrees): check the lamp boxes",
                   app.names[d.lamp].c_str(), hue);
        }
    }
    d.status = d.color_ok ? UA_STATUSCODE_GOOD : UA_STATUSCODE_UNCERTAIN;

    // In black and white, the lamps look much alike, and their colors are
    // gone: whatever the app decides, it can't vouch for it.
    bool all_gray = true;
    for (const Sample& s : app.history) {
        all_gray = all_gray && s.gray;
    }
    if (all_gray) {
        d.status   = UA_STATUSCODE_UNCERTAIN;
        d.color_ok = true;  // not wrong: unknown
        if (!app.decided.gray) {
            syslog(LOG_WARNING, "The picture has no color: is the camera in night mode? The values are uncertain");
        }
    }
    d.gray = all_gray;
    return d;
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

// A value with its status and the time it was seen, as one DataValue: a
// client gets all three, and a subscription sends a new status like a new
// value.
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

static void add_variable(App& app, const std::string& name, const char* description, const UA_DataType* type,
                         const void* value, UA_UInt32 type_definition = UA_NS0ID_BASEDATAVARIABLETYPE) {
    UA_VariableAttributes attributes = UA_VariableAttributes_default;
    attributes.displayName           = UA_LOCALIZEDTEXT(text("en-US"), text(name.c_str()));
    attributes.description           = UA_LOCALIZEDTEXT(text("en-US"), text(description));
    attributes.dataType              = type->typeId;
    attributes.valueRank             = UA_VALUERANK_SCALAR;
    attributes.accessLevel           = UA_ACCESSLEVELMASK_READ;
    UA_Variant_setScalar(&attributes.value, const_cast<void*>(value), type);
    UA_Server_addVariableNode(app.server, node(app, name), node(app, "StackLight"),
                              UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT), UA_QUALIFIEDNAME(app.ns, text(name.c_str())),
                              UA_NODEID_NUMERIC(0, type_definition), attributes, nullptr, nullptr);
}

// State is a standard MultiStateDiscreteType: a number, with the names of
// its values in a property, EnumStrings. The server adds the property with
// the variable; the app fills in the names: "off", then the lamps.
static void name_states(App& app) {
    std::vector<UA_LocalizedText> names;
    names.push_back(UA_LOCALIZEDTEXT(text("en-US"), text("off")));
    for (const std::string& name : app.names) {
        names.push_back(UA_LOCALIZEDTEXT(text("en-US"), text(name.c_str())));
    }
    UA_QualifiedName property   = UA_QUALIFIEDNAME(0, text("EnumStrings"));
    UA_BrowsePathResult browsed = UA_Server_browseSimplifiedBrowsePath(app.server, node(app, "State"), 1, &property);
    if (browsed.statusCode == UA_STATUSCODE_GOOD && browsed.targetsSize > 0) {
        UA_Variant value;
        UA_Variant_setArray(&value, names.data(), names.size(), &UA_TYPES[UA_TYPES_LOCALIZEDTEXT]);
        UA_Server_writeValue(app.server, browsed.targets[0].targetId.nodeId, value);
    }
    UA_BrowsePathResult_clear(&browsed);
}

static void add_nodes(App& app) {
    app.ns = UA_Server_addNamespace(app.server, NAMESPACE);

    UA_ObjectAttributes light = UA_ObjectAttributes_default;
    light.displayName         = UA_LOCALIZEDTEXT(text("en-US"), text("StackLight"));
    light.description         = UA_LOCALIZEDTEXT(text("en-US"), text("A stack light, as the camera sees it"));
    UA_Server_addObjectNode(app.server, node(app, "StackLight"), UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(app.ns, text("StackLight")),
                            UA_NODEID_NUMERIC(0, UA_NS0ID_BASEOBJECTTYPE), light, nullptr, nullptr);

    UA_UInt32 state      = 0;
    UA_String state_name = UA_STRING(text("off"));
    UA_Boolean no        = false;
    UA_Boolean yes       = true;
    UA_Double zero       = 0;
    add_variable(app, "State", "Which lamp is lit: 0 off, 1 the top lamp, and so on; EnumStrings has the names",
                 &UA_TYPES[UA_TYPES_UINT32], &state, UA_NS0ID_MULTISTATEDISCRETETYPE);
    name_states(app);
    add_variable(app, "StateName", "The lit lamp's name, or off", &UA_TYPES[UA_TYPES_STRING], &state_name);
    add_variable(app, "Blinking", "True while the lit lamp blinks", &UA_TYPES[UA_TYPES_BOOLEAN], &no);
    add_variable(app, "ColorMatches", "The lit lamp's color fits its name; if not, check the lamp boxes",
                 &UA_TYPES[UA_TYPES_BOOLEAN], &yes);
    add_variable(app, "Contrast", "How many times brighter the lit lamp is than the next one",
                 &UA_TYPES[UA_TYPES_DOUBLE], &zero);
}

static void publish_decision(App& app) {
    const Decision& d    = app.decided;
    UA_UInt32 state      = static_cast<UA_UInt32>(d.lamp + 1);
    std::string name     = d.lamp >= 0 ? app.names[d.lamp] : "off";
    UA_String state_name = UA_STRING(text(name.c_str()));
    UA_Boolean blinking  = d.blinking;
    UA_Boolean color_ok  = d.color_ok;
    // One decimal is enough, and a value that doesn't change isn't sent to
    // subscribers again: the third decimal would change with every frame.
    UA_Double contrast = std::round(d.contrast * 10) / 10;
    publish(app, "State", &UA_TYPES[UA_TYPES_UINT32], &state, d.status, d.time);
    publish(app, "StateName", &UA_TYPES[UA_TYPES_STRING], &state_name, d.status, d.time);
    publish(app, "Blinking", &UA_TYPES[UA_TYPES_BOOLEAN], &blinking, d.status, d.time);
    publish(app, "ColorMatches", &UA_TYPES[UA_TYPES_BOOLEAN], &color_ok, d.status, d.time);
    publish(app, "Contrast", &UA_TYPES[UA_TYPES_DOUBLE], &contrast, d.status, d.time);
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
    publish_decision(app);
    syslog(LOG_INFO, "OPC UA server at opc.tcp://<camera>:%d, namespace %s", port, NAMESPACE);
}

// ------------------------------------------------------ on the main loop

static const char* status_word(UA_StatusCode status) {
    if (status == UA_STATUSCODE_GOOD) {
        return "good";
    }
    return UA_StatusCode_isUncertain(status) ? "uncertain" : "bad";
}

static gboolean on_sample(gpointer data) {
    auto* delivery = static_cast<Delivery*>(data);
    App& app       = *delivery->app;
    if (delivery->sample.brightness.size() == app.names.size()) {  // not from before a settings change
        app.history.push_back(std::move(delivery->sample));
        if (app.history.size() > WINDOW) {
            app.history.pop_front();
        }
        app.last_frame    = g_get_monotonic_time();
        Decision before   = app.decided;
        app.decided       = decide(app);
        const Decision& d = app.decided;
        if (d.lamp != before.lamp || d.blinking != before.blinking ||
            status_word(d.status) != status_word(before.status)) {
            syslog(LOG_INFO, "Stack light: %s%s (%s)", d.lamp >= 0 ? app.names[d.lamp].c_str() : "off",
                   d.lamp >= 0 ? (d.blinking ? ", blinking" : ", steady") : "", status_word(d.status));
        }
        if (app.server) {
            publish_decision(app);
        }
    }
    delete delivery;
    return G_SOURCE_REMOVE;
}

// No frames for 3 seconds: the values are no longer what the camera sees.
static gboolean on_check_video(gpointer data) {
    App& app = *static_cast<App*>(data);
    if (app.last_frame && g_get_monotonic_time() - app.last_frame > 3 * G_USEC_PER_SEC &&
        app.decided.status != UA_STATUSCODE_BADSENSORFAILURE) {
        app.decided.status = UA_STATUSCODE_BADSENSORFAILURE;
        app.decided.time   = g_get_real_time();
        syslog(LOG_WARNING, "No frames for 3 seconds: the values are marked bad");
        if (app.server) {
            publish_decision(app);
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

    std::vector<cv::Rect2d> boxes;
    for (const std::string& box : split(read_text(app, "Lamps", ""), ';')) {
        double l, t, w, h;
        if (sscanf(box.c_str(), "%lf,%lf,%lf,%lf", &l, &t, &w, &h) == 4 && boxes.size() < MAX_LAMPS) {
            boxes.emplace_back(l, t, w, h);
        }
    }
    std::vector<std::string> names = split(read_text(app, "Names", "red,amber,green"), ',');
    names.resize(boxes.size());  // a name for each box
    for (size_t i = 0; i < names.size(); i++) {
        if (names[i].empty()) {
            names[i] = "lamp " + std::to_string(i + 1);
        }
    }
    app.min_contrast = std::max(1.05, g_ascii_strtod(read_text(app, "MinContrast", "1.5").c_str(), nullptr));
    int port         = CLAMP(atoi(read_text(app, "Port", "4840").c_str()), 1024, 65535);

    bool new_names = names != app.names;
    app.lamps.set(boxes);
    if (new_names) {
        app.names = names;
        app.history.clear();  // the old frames measured other boxes
        app.decided = Decision();
    }
    if (port != app.port) {
        start_server(app, port);
    } else if (new_names && app.server) {
        name_states(app);  // in place: connected clients stay connected
    }
    std::string list;
    for (const std::string& name : app.names) {
        list += (list.empty() ? "" : ", ") + name;
    }
    syslog(LOG_INFO, "%zu lamps: %s; lit means %.2f times brighter than the others", app.names.size(), list.c_str(),
           app.min_contrast);
    if (app.names.size() < 2) {
        syslog(LOG_WARNING, "Set at least two lamp boxes on the settings page");
    }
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
    for (const char* name : {"Port", "Camera", "Lamps", "Names", "MinContrast"}) {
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
