---
title: A gauge over OPC UA
summary: Read a dial gauge with the camera and serve the reading as a standard OPC UA analog value, with its range, its unit and a status that says how sure the camera is.
time: 1 to 2 hours
needs: Lesson 4; the OpenCV track helps
code: yes
---

# Lesson 5: A gauge over OPC UA

## What you'll learn

- How a camera reads a **dial gauge**: the needle's angle between the lowest and highest marks
- How to serve a number as a standard OPC UA **AnalogItemType**, with its scale (**EURange**) and its unit (**EngineeringUnits**), so any SCADA system can show and scale it
- How OPC UA writes units: as **UNECE codes**, turned into numbers
- Status codes for a number: a needle past the end of the scale, or no needle at all
- Why the **middle** of a few readings is better than their average

## The idea

Plants are full of dial gauges no one wired up: pressure on a pipe, temperature on a tank, flow on a pump. Someone walks past and reads them, or nobody does. A camera that can see one can read it all day and tell the plant.

A number alone isn't enough, though. 4.2 of what? On a scale of 0 to 10, or 0 to 600? A plant's own instruments say so, in OPC UA's standard way, and this app does too:

```text
Objects
└── Gauge
    ├── Value            AnalogItem, Double: the reading
    │   ├── EURange          the scale: 0 to 10
    │   └── EngineeringUnits the unit: bar, as the UNECE code BAR
    ├── AboveAlarm       Boolean: the value is above AlarmAbove
    └── AlarmAbove       Double, writable: the alarm limit, the app's setting
```

As in lesson 4, every value comes with a status:

| Status | When | What the plant should do |
| --- | --- | --- |
| `Good` | The needle is on the scale | Trust it |
| `UncertainEngineeringUnitsExceeded` | The needle is past the lowest or highest mark | The value is a best guess, outside `EURange`: look at the gauge |
| `UncertainLastUsableValue` | No needle found: something is in the way | The value is the last good one |
| `BadWaitingForInitialData` | The app just started | Wait a second |
| `BadNoData` | No needle found since the start | Set the three points on the settings page |
| `BadSensorFailure` | No frames for 3 seconds | The values are old: look at the camera |

The needle reading is [OpenCV lesson 3](https://axis.mohome.net/Axis_ACAP_Tutorial_OpenCV/03-gauge/)'s; the OPC UA server and the video thread are lesson 4's.

![1, the camera sees a dial gauge on the machine. 2, inside the camera, the video thread gets 5 frames a second and finds the needle's angle between the lowest and highest marks. It hands the reading to the main loop. 3, the main loop takes the middle reading of the last second, turns it into a value on the gauge's scale, such as 4.18 bar, and decides how sure it is. 4, it writes the Value and its status into the open62541 server, whose Value also carries the scale (EURange) and the unit. 5, an OPC UA client, such as a SCADA system or plant.sh opcua, reads and subscribes over port 4840, and can write AlarmAbove.](images/how-it-works.webp)

## Build, install and run

Load your camera settings in the terminal, as in the earlier lessons:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

The first build takes a few minutes, as in lesson 4. Lessons 3 and 4 use the same port, 4840, so stop them first.

<!-- tabs:install -->
### cam.sh

```sh
cam.sh stop ind_opcua
cam.sh stop ind_light
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/05-gauge
./build.sh
cam.sh install build/Industrial_5_Gauge_1_0_0_aarch64.eap
cam.sh start ind_gauge
cam.sh follow ind_gauge
```

### curl

```sh
for app in ind_opcua ind_light; do
  curl --anyauth -u "$CAM_USER:$CAM_PASS" \
    "http://$CAM/axis-cgi/applications/control.cgi?action=stop&package=$app"
done
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/05-gauge
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_5_Gauge_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_gauge"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_gauge
```
<!-- /tabs -->

At first the app looks for a needle in the middle of the picture, where there may be none. On the test camera it said `No needle found (best ray 43% dark): check the three points`, and served `BadNoData`. Something dark in the middle of the picture could even pass for a needle, and give a reading of nothing, so show it the gauge first.

## Show it the gauge

You need a dial gauge in the camera's view, with a dark needle on a light face. A real one is best. Without one, open the track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) on a phone, a tablet or a second screen, about 1 to 2 m in front of the camera. It has a pressure gauge of 0 to 10 bar: tap the screen for its controls and move the needle with the slider, or choose **Auto**, and the pressure drifts by itself, now and then into the red zone. Light the room, as in lesson 4. If your camera can zoom, or has view areas, frame the panel so the gauge is big in the picture: the more pixels the needle has, the closer the reading.

Open the app's settings page: in the camera's web page, go to **Apps**, and click **Open** on **Industrial 5 Gauge**. Or go straight to `http://<camera address>/local/ind_gauge/index.html`. Click three points on the gauge, as in OpenCV lesson 3: its center, the lowest mark, the highest mark. Then type the values at the lowest and highest marks, the unit, and the alarm limit, and save. The `Camera` setting (default 1) is the view the app reads; set it to 2 or more for a view area.

![The settings page: a picture from the camera of the control panel, with a stack light tower, a pressure gauge of 0 to 10 bar and a display showing 1284. Three points are clicked on the gauge: Center on its middle, Min on the 0 mark and Max on the 10 mark. Below: lowest value 0, highest 10, unit BAR, AboveAlarm when above 8, and the app's latest log lines.](images/page.webp)

The unit is a **UNECE code**, the United Nations' list of unit codes that OPC UA uses: `BAR` bar, `KPA` kilopascal, `PS` psi, `CEL` degree Celsius, `P1` percent, and many more. The page suggests the common ones. The panel's gauge says bar on its face, so the unit is `BAR`, and the red zone starts at 8, so the alarm limit is 8.

## What you should see

```text
ind_gauge[1048605]: Scale 0 to 10 bar, clockwise; alarm above 8
ind_gauge[1048605]: Gauge: 4.18 bar (good)
```

The app logs a reading when it moves by 2% of the scale, or when its status changes. Browse it, as in lessons 3 and 4:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua browse
```

```text
Gauge/Value                   Double              4.18  ns=2;s=Value
Gauge/Value/EURange           Range         0.00 to 10.00  ns=2;i=50001
Gauge/Value/EngineeringUnits  EUInformation  bar (BAR)  ns=2;i=50009
Gauge/AboveAlarm              Boolean            False  ns=2;s=AboveAlarm
Gauge/AlarmAbove              Double              8.00  writable ns=2;s=AlarmAbove
```

`Value` is just a number; its two properties say what it means. Now watch it while the needle moves: to 5.5 bar, into the red zone at 8.5, back to 6, past the end of the scale, to 5, then the gauge hidden, and back.

```sh
tools/plant.sh opcua watch
```

```text
Watching 5 variables; Ctrl+C stops.
11:52:08 UTC  Gauge/Value = 4.18
11:52:08 UTC  Gauge/Value/EURange = 0.00 to 10.00
11:52:08 UTC  Gauge/Value/EngineeringUnits = bar (BAR)
11:52:08 UTC  Gauge/AboveAlarm = False
11:52:08 UTC  Gauge/AlarmAbove = 8.00
11:52:11 UTC  Gauge/Value = 5.63
11:52:15 UTC  Gauge/Value = 8.62
11:52:15 UTC  Gauge/AboveAlarm = True
11:52:19 UTC  Gauge/Value = 6.17
11:52:19 UTC  Gauge/AboveAlarm = False
11:52:23 UTC  Gauge/Value = 10.51  (UncertainEngineeringUnitsExceeded)
11:52:23 UTC  Gauge/AboveAlarm = True  (UncertainEngineeringUnitsExceeded)
11:52:27 UTC  Gauge/Value = 5.12
11:52:27 UTC  Gauge/AboveAlarm = False
11:52:32 UTC  Gauge/Value = 5.12  (UncertainLastUsableValue)
11:52:32 UTC  Gauge/AboveAlarm = False  (UncertainLastUsableValue)
11:52:36 UTC  Gauge/Value = 5.12
11:52:36 UTC  Gauge/AboveAlarm = False
```

The app read 5.63 for 5.5, 8.62 for 8.5 and 6.17 for 6. Across the whole scale, it was within 0.17 bar of the right value, and read 0 and 10 exactly. Most of the difference comes from where the three points were clicked; click them carefully, on the marks' ends. Past the end of the scale, it still says 10.51, its best guess, but marks it. With the gauge hidden, it keeps 5.12 and says it's old. The log says the same:

```text
ind_gauge[1048605]: Above the alarm limit: 8.62 bar (AlarmAbove 8)
ind_gauge[1048605]: Back below the alarm limit: 6.17 bar (AlarmAbove 8)
ind_gauge[1048605]: Above the alarm limit: 10.51 bar (AlarmAbove 8)
ind_gauge[1048605]: The needle is past the highest end of the scale
ind_gauge[1048605]: Gauge: 10.51 bar (uncertain)
ind_gauge[1048605]: Back below the alarm limit: 5.12 bar (AlarmAbove 8)
ind_gauge[1048605]: No needle found (best ray 0% dark): check the three points
ind_gauge[1048605]: Gauge: 5.12 bar (uncertain)
```

The plant can set the alarm limit, as lesson 3's `TooHotAbove`. It must be on the gauge's scale:

```sh
tools/plant.sh opcua write AlarmAbove 7.5
tools/plant.sh opcua write AlarmAbove 12
```

```text
AlarmAbove is now 7.50
The camera said no: BadOutOfRange, The value was out of range.(BadOutOfRange)
```

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17, with [`app/html/index.html`](app/html/index.html) as its settings page. The [`Dockerfile`](Dockerfile) is lesson 4's.

### 1. Reading the needle

`read_gauge()` is OpenCV lesson 3's: it marks the dark parts of the gauge, then walks from the lowest mark to the highest, half a degree at a time, and finds the ray from the center that is dark nearly all the way. The needle's angle becomes a **fraction** of the scale: 0 at the lowest mark, 1 at the highest.

One change: it also looks 15 degrees past both ends, and says what it finds there, so a fraction can be a little below 0 or above 1. OpenCV lesson 3 stopped at the ends. For a plant, a needle past the end is worth knowing about.

### 2. The middle reading

The video thread reads 5 frames a second and hands each reading to the main loop, as in lesson 4. `decide()` keeps the last second, 5 readings, and takes the **middle** one, the median:

```cpp
std::nth_element(found.begin(), found.begin() + found.size() / 2, found.end());
double fraction = found[found.size() / 2];
```

One bad frame, with a shadow or a hand in it, would pull an average off; it doesn't move the middle. If most of the 5 frames found no needle, the app keeps its last value and marks it `UncertainLastUsableValue`.

### 3. A standard analog value

`Value` is added with the standard type `AnalogItemType`. The server adds its `EURange` property by itself; `EngineeringUnits` is optional in the type, so the app adds it, as a property of `Value`. `describe_scale()` fills both in, through `write_property()`, which finds a property by its name, as lesson 4's `name_states()` does:

```cpp
UA_Range range = {app.min_value, app.max_value};
write_property(app, "Value", "EURange", &range, &UA_TYPES[UA_TYPES_RANGE]);
```

A SCADA system that knows the type shows "4.18 bar" on a scale from 0 to 10, with no setup. New settings are written in place: connected clients stay connected. `write_property()` also makes the properties read-only: the scale is the app's to say, not a client's to change.

### 4. Units as numbers

OPC UA doesn't send a unit as text, which could be "kPa", "KPa" or "kilopascal". It uses the UNECE code, turned into a number one letter at a time:

```cpp
for (char c : code) {
    id = id << 8 | static_cast<unsigned char>(c);
}
```

So `KPA` is 0x4B5041, 4935745, and `CEL` is 4408652. Every OPC UA client turns 4935745 back into kilopascal the same way. The table `UNITS` only adds a short name to show, such as `kPa`; a code it doesn't know works too.

### 5. Off the scale

```cpp
int side = fraction < -OFF_SCALE ? -1 : fraction > 1 + OFF_SCALE ? 1 : 0;
...
app.status = side ? UA_STATUSCODE_UNCERTAINENGINEERINGUNITSEXCEEDED : UA_STATUSCODE_GOOD;
```

Within 3% of the ends, the needle is on the scale, and the value is clamped to it: a needle resting on its stop at 0 reads 0, not -0.2. The 3% is a little more than the reading's own error: at first it was 2%, and the test gauge at 0 read -0.22 bar, off the scale. Further out, the value is still the app's best guess, and the status says so.

### 6. Rounding

A camera reads a gauge to about a thousandth of its scale, so the app rounds to that, in decimal steps: 0.1 on a scale of 100. A value that doesn't change isn't sent to subscribers again, so a still needle doesn't flood the plant with new values.

### How we tested it

A laptop screen in front of an AXIS P1465-LE shows the track's control panel, and the tests move its needle over HTTP, so they know the right answer each time. The tests find the gauge in the camera's picture themselves: they compare a picture with the gauge and one without, and the gauge, its dark bezel and white face, is what changed. From its center and size they work out the three points. Then they check readings across the scale, the alarm, a needle past both ends, a hidden gauge, new scales and units, and writes to `AlarmAbove`. Testing changed the app five times: it rounds in decimal steps, after 30.7 came out as 30.700000000000003; the `EURange` the server adds was writable, and is now read-only; `EngineeringUnits` was in OPC UA's own namespace, and is now in the app's; a needle going from one end of the scale to the other now gets a log line for each end; and a needle at 0 read -0.22 bar and was called off the scale, so the margin grew from 2% to 3%.

## Try it yourself

1. **A counterclockwise gauge.** Some gauges go from right to left. Uncheck *The needle goes clockwise* and click the lowest mark on the right. Does the value still go up when the needle moves toward the highest mark?
2. **A wide or narrow window.** Change `WINDOW` to `(3 * FPS)`. Hold a hand in front of the gauge for a second: which status do you see now? What's the cost?
3. **A low alarm.** Add `AlarmBelow` and `BelowAlarm`, like `AlarmAbove` and `AboveAlarm`. A pressure that drops can matter as much as one that climbs.
4. **The instrument's range.** OPC UA's `AnalogItemType` can also have an `InstrumentRange`: the range the instrument itself can show, which can be wider than `EURange`, the normal range. Add one, from two new settings.
5. **A light needle.** Some gauges have a light needle on a dark face, which `read_gauge()` can't see: it looks for dark rays. Add a setting that uses `THRESH_BINARY` instead of `THRESH_BINARY_INV`, as in OpenCV lesson 3's exercises. Axis's gauge reader, below, checks whether the face is dark and turns the picture around by itself: try that too.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) shows how. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how decide() in lessons/05-gauge/app/main.cpp turns the needle readings into a value and a status, and why it uses the median.
```

**Change it.** This is exercise 3 from *Try it yourself*. In **Agent** mode:

```text
In lessons/05-gauge, add a writable AlarmBelow (Double, saved as a setting, like AlarmAbove) and a BelowAlarm (Boolean) under Gauge. Add AlarmBelow to the manifest and the settings page. Build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- `AlarmBelow` has its own read and write callbacks, checked against the scale, like `read_alarm()` and `write_alarm()`.
- `BelowAlarm` is published in `publish_value()`, with the same status as `Value`.
- `tools/plant.sh opcua write AlarmBelow 5` works, and `AlarmBelow 500` is refused.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot used one pair of callbacks for both limits, telling them apart by their node, instead of a pair of their own; it works the same. `write AlarmBelow 5` saved the setting, and `AlarmBelow 500` was refused with `BadOutOfRange`.

## If something goes wrong

<details>
<summary><code>No needle found</code>, and the value is uncertain or <code>BadNoData</code></summary>

The three points don't match the gauge, or the needle is too thin or too light. Click the points again on the settings page, on a fresh picture. The log says how dark the best ray was: well below 70% means the app found nothing like a needle.

</details>

<details>
<summary>The value is a little off, all the time</summary>

The points are a little off: a center a few pixels from the needle's pivot makes every angle slightly wrong. Click the center exactly on the pivot, and the lowest and highest marks on their ends, the parts nearest the edge.

</details>

<details>
<summary><code>UncertainEngineeringUnitsExceeded</code>, with the needle on the scale</summary>

The lowest or highest mark was clicked short of the scale's end, so the needle at the end looks past it. Click the marks again.

</details>

<details>
<summary><code>Unit 'KILOPASCAL' is not a UNECE code</code></summary>

The unit must be the code, of up to 3 letters or digits: `KPA`, not `kilopascal`. The OPC Foundation lists all codes in [UNECE_to_OPCUA.csv](https://github.com/OPCFoundation/UA-Nodeset/blob/latest/Schema/UNECE_to_OPCUA.csv).

</details>

<details>
<summary><code>Could not start the OPC UA server on port 4840</code></summary>

Lesson 3's or 4's app already uses the port. Stop it with `cam.sh stop ind_opcua` or `cam.sh stop ind_light`, or set `Port` to another number. The app keeps running and starts the server at once.

</details>

## Axis's examples

Axis's own example code for the parts, to compare with:

- [`opc-ua-server-acap`](https://github.com/AxisCommunications/opc-ua-server-acap): an OPC UA server with open62541.
- [`using-opencv`](https://github.com/AxisCommunications/acap-native-sdk-examples/tree/main/using-opencv): building OpenCV and filtering frames with it.
- [`opc-ua-gaugereader-acap`](https://github.com/AxisCommunications/opc-ua-gaugereader-acap): reads an analog gauge with video analytics, and serves the value over OPC UA.

## Next

The camera reads a light and a gauge. In [lesson 6](../06-alarms/README.md) it raises alarms: any of the camera's own events, such as an input or a tampered view, as Modbus inputs a PLC can act on.
