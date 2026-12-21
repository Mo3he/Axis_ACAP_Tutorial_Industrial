# Instructions for AI assistants

This repository is the Industrial track of a beginner tutorial for ACAP, the app platform of Axis network cameras. Each folder in `lessons/` is one complete app with a lesson text (`README.md`). The apps connect the camera to PLCs and plant systems over Modbus TCP and OPC UA. The reader has done the Foundations lessons (<https://github.com/Mo3he/Axis_ACAP_Tutorials>) but is often new to C++, networking and industrial protocols: explain what you change, keep code simple, and keep the style of the existing lesson code.

Foundations lesson 6 (<https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/>) explains this file to readers.

## This track

- The apps are **C++17** (`main.cpp`), built with `$CXX`. GLib and the ACAP APIs are used as in C; small classes, `std::lock_guard`, `std::array` and `std::vector` where they make the code shorter and safer. No exceptions. Use GLib types only where a GLib or ACAP function asks for them; never pass a C++ `bool*` where an API wants a `gboolean*`.
- Like the Foundations apps, they run a `GMainLoop`, with settings callbacks that schedule `apply_settings()` with `g_timeout_add()`. In *How the apps are written* below, read `main.cpp` for `main.c`.
- Network clients are served by a `GThreadedSocketService`, one thread per connection. Those threads may block, but must never touch settings or events: they read shared values through a class with a mutex, and hand changes to the main loop with `g_idle_add()`.
- Lesson 1's Modbus TCP code is written from the specification, without a library: the 7-byte MBAP header, then the PDU; big-endian 16-bit values; exceptions 1 (function), 2 (address), 3 (value). Keep the register map in the comment at the top of `main.cpp` and in the lesson README in step with the code.
- Apps can't use ports below 1024 (they don't run as root): Modbus uses 1502, OPC UA 4840, both from a `Port` setting.
- Lesson 3's OPC UA server uses open62541, built from source in the lesson's `Dockerfile` (a fixed version, checked against its SHA-256) and linked statically. The server runs on the main loop: `UA_Server_run_iterate()` from a GLib timer, no threads. Its variables have string node IDs in the app's namespace; a writable one validates in a callback value source and returns a status code such as `UA_STATUSCODE_BADOUTOFRANGE`. If you link more of open62541's `deps/`, add their notices to the `LICENSE` step in the Dockerfile.
- Lesson 4 adds OpenCV (built in the Dockerfile, as in the OpenCV track) and a video thread: it only measures frames and hands the numbers to the main loop with `g_idle_add()`; the server, settings and decisions stay on the main loop. Every value is published as a `UA_DataValue` with a status code and the frame's time; keep a status honest (`Uncertain` when the camera can't be sure, such as no color in night mode) rather than a guess marked `Good`.
- Lesson 5 serves a number as a standard `AnalogItemType`: `EURange` from the scale settings and `EngineeringUnits` with the UNECE code's unit id (its letters as bytes) in the OPC Foundation's units namespace, both written in place and read-only. A needle past the scale keeps its value with `UncertainEngineeringUnitsExceeded`; no needle keeps the last value with `UncertainLastUsableValue`.
- Lesson 6 subscribes to any events from its `Events` setting (`name|topic|key:type=value|statekey`, `;`-separated; a topic level without a namespace inherits its parent's) and serves them with lesson 1's Modbus code: discrete input N the state, input register N a count. Keep addresses stable: new registers go after the existing ones. The settings page reads the camera's events with `GetEventInstances`.
- Lesson 7 makes the same events OPC UA Alarms and Conditions, with open62541 built with `UA_ENABLE_SUBSCRIPTIONS_ALARMS_CONDITIONS` and `UA_NAMESPACE_ZERO=FULL` (the OPC Foundation's node set, downloaded in the Dockerfile): one `OffNormalAlarmType` condition per event under the Camera object, which is an event notifier. The `Events` setting has a fifth field, the severity (1 to 1000). Raising sets ActiveState true, and open62541 sends the event; ending sets it false and calls `UA_Server_triggerConditionEvent()`. `set_state()` writes the state with a source timestamp, which open62541 uses as the event's Time. Retain stays true until the alarm is inactive and acknowledged.
- Lesson 8 reads up to four holding registers in one request and sends the formatted text with the documented `dynamicoverlay.cgi?action=settext&text_index=N` call (Axis VAPIX Overlay API, dynamic text), from the polling thread, with the app's VAPIX service account (D-Bus `GetCredentials`) and libcurl, only when the text changed. The call is documented but not yet device-tested: don't write that it works, or show a log, until a camera run has seen it. The formatting is in `app/format.h` with a host test in `test/`.
- Lesson 9 is an OPC UA client with open62541 (built as in lesson 3; the client is part of the same library). A thread of its own runs `UA_Client_run_iterate()`: it connects, subscribes to up to five nodes from the `Nodes` setting (`label=nodeid`, separated by `|`, because a node ID has a `;` in it), and reads each notification's status code. Only a `Good` status with a number shows as a number; anything else shows `--` and is logged once. A lost connection ends the client and starts a new one after 5 s. The overlay call is lesson 8's `Overlay` and `show()`; the first node feeds the event Value high through the main loop. The `Makefile` makes GCC's `maybe-uninitialized` warning from open62541's own code not an error. `tools/plant.sh opcua-plc` is the server to test with.
- Lesson 10 reads named tags (`NAME:TYPE`, type DINT, REAL or BOOL, from its `Tags` setting) from a ControlLogix PLC with libplctag, built in the Dockerfile from a pinned version and checksum and linked statically (used under the MPL 2.0, its license added to the package's `LICENSE`). The polling thread creates one libplctag tag per name (`protocol=ab-eip&plc=controllogix&gateway=host:port&path=1,0&name=...`), reads them with `plc_tag_read()` and logs one line when a value changed; it only reads, never writes. A tag the PLC doesn't have is logged once and tried again every 5 s; a failure to reach the PLC closes all tags. Tag names and the address are checked for `&` and `=` before they go into the attribute string. `tools/plant.sh enip` runs libplctag's `ab_server` (same pinned source, `tools/plant/Dockerfile.enip`) and `tools/plant/enip.py`, which writes new values every second with `tag_rw2`. We have only tested against that emulator: don't write that it works on a real ControlLogix.
- `site/panel/panel.js` draws the control panel for the vision lessons; `tools/devtest/target/panel.js` in the standards repo is a copy for the test screen. Change both together.
- `tools/plant.sh` runs the plant side (a Modbus client, a simulated PLC, an OPC UA client and a simulated OPC UA server) in a container built from `tools/plant/`. Test a change with it before you call it done.

## How the apps are built

- Apps are cross-compiled inside the ACAP Native SDK container image, `axisecp/acap-native-sdk:12.10.0-<arch>-ubuntu24.04`. Nothing is compiled on the host. Don't suggest installing a compiler, the SDK or libraries on the computer.
- Build a lesson with `./build.sh` in its folder. It runs the lesson's `Dockerfile` with Docker or Podman and leaves the package (`*.eap`) in `build/`. `ARCH=armv7hf ./build.sh` builds for older 32-bit cameras.
- Each `app/` folder has `manifest.json` (schema 2.0.0), `Makefile`, `LICENSE` and the C code. The `Makefile` lists the libraries in `PKGS` and gets their flags from `pkg-config`. Add a library there, by its pkg-config name, when the code needs it.
- The code is compiled with `-Wall -Wextra -Werror`: every warning stops the build. Fix warnings; don't remove the flags.
- When you change a lesson, build it and read the compiler output. A change isn't done until `./build.sh` succeeds.

## The real APIs are in `.sdk/`

- `tools/sdk-headers.sh` copies the SDK's header files into `.sdk/<arch>/include/`. If `.sdk/` is missing, ask the reader to run it.
- **Before you use an ACAP function, look up its declaration in `.sdk/aarch64/include/` and use that exact signature.** Don't guess names or arguments from memory or from other SDK versions: ACAP APIs have changed between versions, and a made-up function only fails when the reader builds.
- Where the APIs used here live. Include them the way the lessons do, for example `#include <axsdk/axparameter.h>`; the table shows where the declarations are:

| API | Header in `.sdk/aarch64/include/` | Used for |
| --- | --- | --- |
| axparameter | `axsdk/ax_parameter/ax_parameter.h` | the app's settings |
| axevent | `axsdk/axevent/` | sending and receiving camera events |
| VDO | `vdo/vdo-stream.h`, `vdo/vdo-buffer.h`, `vdo/vdo-frame.h` | video frames |
| larod | `larod.h` | running models on the AI accelerator |
| Axoverlay 2 | `axoverlay2.h` | drawing overlays on the video (ARTPEC-7, -8, -9 only) |
| bbox | `bbox.h` | drawing boxes on the video |
| GLib, GIO | `glib-2.0/` | main loop, timers, strings, HTTP server |
| Jansson | `jansson.h` | JSON |
| Paho MQTT | `MQTTClient.h` | MQTT (the library itself is built in the lesson's `Dockerfile`) |

- Official documentation: <https://developer.axis.com/acap/>, the API reference at <https://developer.axis.com/acap/api/native-sdk-api/>, the manifest at <https://developer.axis.com/acap/develop/manifest-schemas/>, and the examples at <https://github.com/AxisCommunications/acap-native-sdk-examples>.

## How the apps are written

- One `main.c` per app, plain C with GLib. A `GMainLoop` runs the app; timers use `g_timeout_add_seconds()`; `SIGTERM` and `SIGINT` quit the loop through `g_unix_signal_add()`.
- Logging is `syslog()`. The camera's system log keeps `LOG_INFO` and more important messages, and leaves out `LOG_DEBUG`, even when the app sends it with `setlogmask()` (Foundations lesson 5).
- Settings are declared in `manifest.json` under `paramConfig` and read with axparameter. Never call `ax_parameter_*` from inside a parameter callback: that deadlocks. A callback only logs the change and schedules the real work on the main loop with `g_timeout_add()`, 300 ms later, as lesson 2 does; an `apply_pending` flag makes sure several changes at once are applied together, once.
- Check every return value and every `GError`, log a clear message, and free what you allocate. Long-running work must not block the main loop.
- Leave `version` and `appName` in `manifest.json` as they are, unless the reader asks. The lesson text installs the package by its file name, which contains the version, and a new `appName` installs a second app next to the old one.
- Keep the comments short and for beginners, like the existing ones.

## Keep a change small

The reader is following a lesson, and compares your change with the lesson text.

- Change the app: the files in `app/`, and the `Makefile` or `Dockerfile` when needed. Don't edit `README.md`, the exercises, images or other lessons unless the reader asks.
- Don't change behavior that wasn't asked for, such as how often the app logs, what it logs, thresholds or features. If the request needs such a change, say so.
- Keep the comments that explain the code. Update a comment only where the code it describes has changed.
- Never write example log lines or output you haven't seen. To show the result, ask the reader to run the app and paste its log.

## Running on the camera

- `tools/cam.sh` talks to the camera with curl: `cam.sh install build/*.eap`, `cam.sh start <appName>`, `cam.sh logs <appName>`, `cam.sh set <appName> <setting> <value>`. `cam.sh help` lists everything.
- `cam.sh` reads the camera's address and login from environment variables, which the reader keeps in `~/acap/Axis_ACAP_Tutorials/camera.env`. **Never open, print or copy `camera.env`, and never put a camera password in code, a command or a file.**
- `camera.env` also sets `VENDOR` and `VENDOR_ID`, which `build.sh` writes into the package. In a terminal that hasn't loaded it, `./build.sh` still works, but the package has the placeholder vendorId `0000000000`, and the camera refuses to replace an installed copy (error 27) or, on AXIS OS 13, to install it at all (error 53). So use `./build.sh` to check that the code compiles, and let the reader install with the VS Code task **ACAP: build, install and start this lesson**, which loads `camera.env` first.
- After a change, the check is: build, install, start, then read the log with `cam.sh logs <appName>`. Ask the reader to paste the log lines if you can't run the commands yourself.
- `cam.sh` prints the curl command for each request; the lessons show both.

## Editing the lesson texts

Only when the reader asks for it:

- American English, sentence-case headings, no em dashes, `->` for menu paths such as **System -> Plain config**.
- Say **Axis device** for Axis hardware in general; say *camera* only where a camera is meant (video, or the reader's own test camera). Never rename what real output or a screenshot shows.
- Shell (scripts and shell blocks): `"$FOO"`, not `"${FOO}"`, unless braces are needed (`${FOO:-x}`, `${FOO}_bar`); static strings in single quotes, or none for one plain word; always quote expansions.
- Images are WebP or SVG.
- Test every command you add to a lesson.
