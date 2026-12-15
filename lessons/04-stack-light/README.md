---
title: A stack light over OPC UA
summary: Read a machine's stack light with the camera, which lamp is lit, steady or blinking, and serve it over OPC UA as a standard multi-state value, with a status that says how sure the camera is.
time: 1 to 2 hours
needs: Lesson 3; the OpenCV track helps
code: yes
---

# Lesson 4: A stack light over OPC UA

## What you'll learn

- How a camera can read a **stack light**, the lamp tower on a machine, by position and brightness, and why color alone isn't enough
- How to tell **steady** from **blinking** with a few seconds of frames
- How to serve a state as a standard OPC UA **MultiStateDiscreteType**, so any SCADA system shows its names
- What OPC UA **status codes** are for: Good, Uncertain and Bad tell the plant how far to trust a value, which Modbus can't
- How to keep blocking video work in a **thread** and the server on the main loop

## The idea

Most machines have a stack light: green while it runs, amber when it waits for material, red when it stopped. Older machines have no network at all, so the stack light is the only way to know what they're doing. A camera that can see it can tell the plant, with no wiring into the machine.

This app watches a stack light and serves it over OPC UA:

```text
Objects
└── StackLight
    ├── State          MultiStateDiscrete: 0 off, 1 red, 2 amber, 3 green
    │   └── EnumStrings    the names: off, red, amber, green
    ├── StateName      String: the lit lamp's name, or off
    ├── Blinking       Boolean
    ├── ColorMatches   Boolean: the lit lamp's color fits its name
    └── Contrast       Double: how much brighter the lit lamp is than the next one
```

Every value comes with a **status**. A Modbus register is just a number: the PLC can't tell a fresh reading from a stuck one. In OPC UA, each value carries a status code that a SCADA system shows, colors and logs:

| Status | When | What the plant should do |
| --- | --- | --- |
| `Good` | The lit lamp is clear, and its color fits | Trust it |
| `Uncertain` | A lamp is lit, but its color doesn't fit its name; or the picture has no color (night mode) | Check the camera's setup |
| `UncertainLastUsableValue` | The light is changing, or it's unclear | Wait: the value is the last good one |
| `BadWaitingForInitialData` | The app just started | Wait a few seconds |
| `BadSensorFailure` | No frames for 3 seconds | The values are old: look at the camera |

The vision part uses OpenCV, as in the [OpenCV track](https://axis.mohome.net/Axis_ACAP_Tutorial_OpenCV/); the OPC UA part is lesson 3's open62541.

![1, the camera sees the machine's stack light. 2, inside the camera, the video thread gets 5 frames a second and measures each lamp's box: its brightness and color. It hands the numbers to the main loop. 3, the main loop keeps the last 4 seconds and decides which lamp is lit, steady or blinking, and how sure it is. 4, it writes the State, the other values and their status into the open62541 server. 5, an OPC UA client, such as a SCADA system or plant.sh opcua, reads and subscribes over port 4840.](images/how-it-works.webp)

## Build, install and run

Load your camera settings in the terminal, as in the earlier lessons:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

The first build takes a few minutes: it builds OpenCV and open62541 before the app. Later builds reuse them. Lesson 3's app uses the same port, 4840, so stop it first.

<!-- tabs:install -->
### cam.sh

```sh
cam.sh stop ind_opcua
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/04-stack-light
./build.sh
cam.sh install build/Industrial_4_Stack_light_1_0_0_aarch64.eap
cam.sh start ind_light
cam.sh follow ind_light
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=stop&package=ind_opcua"
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/04-stack-light
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_4_Stack_light_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_light"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_light
```
<!-- /tabs -->

## Show it the lamps

You need a stack light in the camera's view. A real one is best. Without one, open the track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) on a phone, a tablet or a second screen, about 1 to 2 m in front of the camera. It shows a machine's panel with a stack light tower: tap the screen for its controls, and choose the lit lamp, blinking, or **Auto**, which runs a machine by itself. Light the room: in a dark room the screen is the brightest thing the camera sees, its exposure follows the screen, and lit lamps turn white. If your camera can zoom, or has view areas, frame the panel so it fills the picture.

Open the app's settings page: in the camera's web page, go to **Apps**, and click **Open** on **Industrial 4 Stack light**. Or go straight to `http://<camera address>/local/ind_light/index.html`. Draw a box over each lamp, top first: choose the lamp, then drag over it in the picture. Keep each box inside its lamp. Type the lamps' names, top first, and save. The `Camera` setting (default 1) is the view the app reads; set it to 2 or more for a view area.

![The settings page: a picture from the camera of the control panel, with a stack light tower, a pressure gauge, pilot lights, buttons and a display showing 1284. A numbered box is drawn over each of the tower's three lamps; the bottom one, green, is lit. Above the picture, a choice of lamp 1 red, 2 amber, 3 green, or a new lamp.](images/page.webp)

The names `red`, `amber` (or `orange`), `yellow`, `green` and `blue` are colors the app can check. `white`, and any other name, such as `stop`, work too, without the color check.

## What you should see

```text
ind_light[1279111]: OPC UA server at opc.tcp://<camera>:4840, namespace https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial
ind_light[1279111]: 3 lamps: red, amber, green; lit means 1.50 times brighter than the others
ind_light[1279111]: The camera offers 2 sizes in 16:9; the smallest from 640x360 is 1920x1080
ind_light[1279111]: Camera 1, frames: 1920x1080 NV12
ind_light[1279111]: Stack light: green, steady (good)
```

The app asks for the smallest frame size the camera offers from 640x360, as in the OpenCV track: on this AXIS P1465-LE, with AXIS OS 11.11, that is 1920x1080. Any size is fine: the boxes are in percent of the picture.

Browse it, as in lesson 3:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua browse
```

```text
StackLight/State              UInt32                 3  ns=2;s=State
StackLight/State/EnumStrings  LocalizedText [off, red, amber, green]  ns=2;i=50001
StackLight/StateName          String             green  ns=2;s=StateName
StackLight/Blinking           Boolean            False  ns=2;s=Blinking
StackLight/ColorMatches       Boolean             True  ns=2;s=ColorMatches
StackLight/Contrast           Double              2.10  ns=2;s=Contrast
```

`State` is 3, and its `EnumStrings` say what 3 means. Now watch it while the light changes: here from green to amber, then red blinking, then off.

```sh
tools/plant.sh opcua watch
```

```text
Watching 6 variables; Ctrl+C stops.
11:44:48 UTC  StackLight/State = 3
11:44:48 UTC  StackLight/State/EnumStrings = [off, red, amber, green]
11:44:48 UTC  StackLight/StateName = green
11:44:48 UTC  StackLight/Blinking = False
11:44:48 UTC  StackLight/ColorMatches = True
11:44:48 UTC  StackLight/Contrast = 2.10
11:44:49 UTC  StackLight/Contrast = 2.20
11:44:52 UTC  StackLight/ColorMatches = True  (UncertainLastUsableValue)
11:44:52 UTC  StackLight/Contrast = 2.20  (UncertainLastUsableValue)
11:44:52 UTC  StackLight/Blinking = False  (UncertainLastUsableValue)
11:44:52 UTC  StackLight/StateName = green  (UncertainLastUsableValue)
11:44:52 UTC  StackLight/State = 3  (UncertainLastUsableValue)
11:44:52 UTC  StackLight/ColorMatches = True
11:44:52 UTC  StackLight/Contrast = 2.00
11:44:52 UTC  StackLight/Blinking = False
11:44:52 UTC  StackLight/StateName = amber
11:44:52 UTC  StackLight/State = 2
11:45:01 UTC  StackLight/ColorMatches = True  (UncertainLastUsableValue)
11:45:01 UTC  StackLight/Contrast = 2.00  (UncertainLastUsableValue)
11:45:01 UTC  StackLight/Blinking = False  (UncertainLastUsableValue)
11:45:01 UTC  StackLight/StateName = amber  (UncertainLastUsableValue)
11:45:01 UTC  StackLight/State = 2  (UncertainLastUsableValue)
11:45:05 UTC  StackLight/ColorMatches = True
11:45:05 UTC  StackLight/Contrast = 2.00
11:45:05 UTC  StackLight/Blinking = True
11:45:05 UTC  StackLight/StateName = red
11:45:05 UTC  StackLight/State = 1
11:45:13 UTC  StackLight/Contrast = 0.00
11:45:13 UTC  StackLight/Blinking = False
11:45:13 UTC  StackLight/StateName = off
11:45:13 UTC  StackLight/State = 0
```

Each change starts with a moment of `UncertainLastUsableValue`: the light is changing, so the app keeps the last value and says so. Red blinking takes about 4 seconds, the time the app needs to see it go on and off and on. `plant.sh` prints the status only when it isn't `Good`.

Some clients, such as Python's asyncua, treat any status but `Good` as an error when they read, unless you ask them not to. That's a choice of the client: the value is there, with its status.

Now name the lamps in the wrong order on the settings page, `green, amber, red`, with green lit:

```text
ind_light[1029767]: The red lamp looks the wrong color (hue 119 degrees): check the lamp boxes
ind_light[1029767]: Stack light: red, steady (uncertain)
```

```text
StackLight/StateName          String               red  ns=2;s=StateName  (Uncertain)
StackLight/ColorMatches       Boolean            False  ns=2;s=ColorMatches  (Uncertain)
```

The app still says what it sees, the bottom lamp, but marks it `Uncertain`, so nobody acts on a red light that is really green.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17, with [`app/html/index.html`](app/html/index.html) as its settings page.

### 1. Two libraries in one Dockerfile

The [`Dockerfile`](Dockerfile) builds OpenCV, as the OpenCV track does, then open62541, as lesson 3 does, then the app. Both are static, so the app is one program. The package's `LICENSE` gets both libraries' licenses and the notices of what they bundle.

### 2. A thread for the video

Waiting for a frame blocks, like lesson 2's wait for the PLC. So `watch_video()` runs on a thread of its own. For each frame it measures every lamp's box and hands the numbers to the main loop:

```cpp
auto* delivery        = new Delivery{&app, {}};
delivery->sample.time = g_get_real_time();
...
g_idle_add(on_sample, delivery);
```

It never touches the OPC UA server: the server, the settings and the decisions all live on the main loop, as in lesson 3. The thread reads the lamp boxes through the `Lamps` class, with a mutex, because the main loop changes them when the settings change.

### 3. Measuring a lamp

`measure()` converts only the lamp's box to color, as OpenCV lesson 2 does, and takes the average. From it, the **brightness** (the brightest of red, green and blue) and the **hue** (the color's angle on the color wheel: red 0, yellow 60, green 120, blue 240 degrees):

```cpp
cv::Mat3f pixel(1, 1, cv::Vec3f(color[0] / 255, color[1] / 255, color[2] / 255));
cv::Mat3f hsv;
cv::cvtColor(pixel, hsv, cv::COLOR_BGR2HSV);
```

### 4. Which lamp is lit

A lit lamp is bright, but so is an unlit lamp in a bright hall, and a camera's exposure changes all the time. So the app doesn't use a fixed brightness. `lit_lamp()` compares the lamps with each other: the brightest one is lit if it's at least `MinContrast` (1.5) times brighter than the next. If none stands out, all are off.

### 5. Steady or blinking

One frame can't tell steady from blinking: a blinking lamp is sometimes off. `decide()` looks at the last 4 seconds, 20 frames:

- one lamp, going on and off at least twice: **blinking**;
- the same answer for the last second: **steady**, or **off**;
- anything else: the light is changing. The app keeps what it decided before and marks it `UncertainLastUsableValue`.

5 frames a second sees blinks up to about 2.5 a second; 4 seconds catches slow ones, down to one flash every 2 seconds. The cost is that a blink that stops is seen up to 4 seconds late.

### 6. Checking the color

Position says which lamp is lit; color checks it. `color_fits()` has a wide range of hues for each name: red is 330 to 40 degrees, because **a bright red lamp looks orange to a camera**, around 30 degrees. The check catches a clearly wrong color, such as boxes in the wrong order, not a shade.

Bright pixels can be **clipped**: when two of the camera's colors reach the top, a red lamp looks yellow there, and any lamp white, whatever its color. So `measure()` counts them, and takes the lamp's color from the other pixels only. If most of a lamp is clipped, the frame isn't used for the color check at all. If every frame is clipped, the app can't tell, and doesn't say the color is wrong. The fix for that is the camera's exposure, or less light on the lamp, not the code.

### 7. A standard multi-state value

`State` is added with the standard type `MultiStateDiscreteType`. The server adds its `EnumStrings` property by itself, and `name_states()` fills in the names:

```cpp
UA_QualifiedName property   = UA_QUALIFIEDNAME(0, text("EnumStrings"));
UA_BrowsePathResult browsed = UA_Server_browseSimplifiedBrowsePath(app.server, node(app, "State"), 1, &property);
```

A SCADA system that knows the type shows "amber", not 2, with no setup. New names on the settings page are written in place: connected clients stay connected.

### 8. Value, status and time together

`publish()` writes each value as a `UA_DataValue`, with its status and the time of the frame, in one go:

```cpp
dv.status             = status;
dv.hasStatus          = true;
dv.sourceTimestamp    = time * UA_DATETIME_USEC + UA_DATETIME_UNIX_EPOCH;
dv.hasSourceTimestamp = true;
UA_Server_writeDataValue(app.server, node(app, name), dv);
```

A subscriber gets a new status like a new value: that's how the watch above shows `(UncertainLastUsableValue)` while the value itself stays the same. The time is when the app got the frame, not when the client asked.

### How we tested it

A laptop screen in front of an AXIS P1465-LE shows the track's control panel, and the tests switch its lamps over HTTP, so they know the right answer each time. The tests find the lamps in the camera's picture themselves, light each one in turn, and check steady, blinking at 0.5, 1 and 2 flashes a second, off, wrong names, new names and night mode. Watching real frames changed the app five times: the window grew from 2 to 4 seconds to see slow blinks; the color check got wide ranges, because red looks orange; it skips clipped frames, because a bright lamp looks yellow; changing the names stopped restarting the server; and in night mode, where the app saw `off` with green lit, it now marks its values `Uncertain`. The light in the room matters as much: in the dark, the screen set the camera's exposure and lit lamps turned white; with the room lit, they kept their colors.

## Try it yourself

1. **A fourth lamp.** Many stack lights have a blue or white lamp on top. Add one on the settings page. What does `State` count up to now, and what's in `EnumStrings`?
2. **Faster or slower.** Change `FPS` to 10 and `WINDOW` to `(2 * FPS)`. Which blinks does the app see now, and which does it miss?
3. **How long in each state.** Add a variable `SecondsInState` (UInt32) that counts how long the light has had its state. A plant uses that for downtime: red for 30 minutes is a problem, red for 30 seconds isn't.
4. **Two lamps at once.** Some machines light amber and red together. What does the app say? How would you report two lit lamps?

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) shows how. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how decide() in lessons/04-stack-light/app/main.cpp tells a steady lamp from a blinking one, and when it uses UncertainLastUsableValue.
```

**Change it.** This is exercise 3 from *Try it yourself*. In **Agent** mode:

```text
In lessons/04-stack-light, add a variable SecondsInState (UInt32) under StackLight: the seconds since State or Blinking last changed, published with the same status as State. Build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- It's added in `add_nodes()` and written in `publish_decision()`, like the others.
- It starts again at 0 when the lamp or the blinking changes, not when only the status changes.
- `tools/plant.sh opcua watch` shows it counting.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot also published SecondsInState once a second between frames, so it counts while nothing changes. In front of the control panel it counted 9, then 13 on green, and started again at 0 for red, and again when red started to blink.

## If something goes wrong

<details>
<summary>The state stays <code>off</code> while a lamp is lit</summary>

The lit lamp isn't 1.5 times brighter than the others in the camera's picture. Check that each box is inside its lamp, on the settings page. In a very bright room, or with lamps that are dim when lit, lower *A lit lamp is at least this many times brighter* to 1.3. The `Contrast` variable shows how much brighter the lit lamp is.

</details>

<details>
<summary><code>ColorMatches</code> is false, or the log says <code>looks the wrong color</code></summary>

The boxes are in a different order from the names, or a box covers the wrong lamp. Draw the boxes again, top lamp first. The hue in the log line says what the camera sees: around 330 to 40 is red, 25 to 70 amber, 75 to 170 green. Red and amber overlap, because a bright red lamp looks orange.

</details>

<details>
<summary>Everything is <code>UncertainLastUsableValue</code></summary>

The app can't settle on one answer: the light changes often, or two lamps look lit. A lamp that flickers faster than 2.5 times a second is too fast for 5 frames a second.

</details>

<details>
<summary><code>Could not start the OPC UA server on port 4840</code></summary>

Lesson 3's app, or another OPC UA server, already uses the port. Stop it with `cam.sh stop ind_opcua`, or set `Port` to another number. The app keeps running and starts the server at once.

</details>

<details>
<summary><code>The picture has no color: is the camera in night mode?</code></summary>

In the dark, the camera switches to black and white, with infrared. Then the lamps look much alike and their colors are gone, so the app marks every value `Uncertain`. On the test camera it said `off` while green was lit. Light the machine, or set the camera's day-night mode to day in its image settings.

</details>

## Axis's examples

Axis's own example code for the parts, to compare with:

- [`opc-ua-server-acap`](https://github.com/AxisCommunications/opc-ua-server-acap): an OPC UA server with open62541.
- [`using-opencv`](https://github.com/AxisCommunications/acap-native-sdk-examples/tree/main/using-opencv): building OpenCV and filtering frames with it.
- [`opc-ua-colorchecker-acap`](https://github.com/AxisCommunications/opc-ua-colorchecker-acap): checks whether an area of the view has a color, and serves the answer over OPC UA, as a Boolean.

## Next

The camera reads a light, a state. In [lesson 5](../05-gauge/README.md) it reads a number: a gauge's needle, served as a standard OPC UA analog value, with its range and unit.
