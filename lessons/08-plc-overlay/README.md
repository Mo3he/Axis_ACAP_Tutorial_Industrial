---
title: PLC values on the video
summary: The camera reads several PLC values in one Modbus request and shows them as one line of text on the video, with the camera's dynamic text, once a second.
time: 60 to 90 minutes
needs: Lesson 2
code: yes
---

# Lesson 8: PLC values on the video

## What you'll learn

- How to read **several PLC values in one Modbus request**, and scale them (253 means 25.3)
- How to turn them into **one line of text**, and put it on the video with the camera's **dynamic text**
- How to send the text **only when it changed**, and show a different text when the PLC goes away
- How a call to the camera's own VAPIX API works from inside an app, with the app's **own service account**

## The idea

Lesson 2 turned one PLC value into a camera event. A plant operator watching the video often wants the values themselves next to the picture: the tank level, the temperature, the flow. The camera can burn them into the video, so every recording has them.

This app reads up to four holding registers from a PLC every `PollSeconds`, in **one** request (function 3 with a count of up to 4). It fills a text such as `Tank 52 pct  Temp 25.3 C  Flow 0` and sends it to the camera's **dynamic text**. When the PLC goes away, it sends `PLC offline`, so nobody trusts an old number.

The app only reads from the PLC. It never writes.

Why dynamic text, and not a new overlay each time? In a real demo, the overlay API (`setText` in the JSON API) flashed the overlay every time it was updated. A text overlay that contains the modifier `#D`, filled with `dynamicoverlay.cgi?action=settext`, did not flash. You check this yourself in [What you should see](#what-you-should-see).

You don't need a PLC: `tools/plant.sh plc` runs a simulated one. The register map is lesson 2's, with three more registers:

| Address | Type | Holds |
| --- | --- | --- |
| 0 | Holding register | The tank's level in %, 0 to 100 |
| 1 | Holding register | The temperature in tenths of a degree C (253 is 25.3 C) |
| 2 | Holding register | The flow in liters a minute: 0 while the pump is off, 120 while it is on |
| 3 | Holding register | A counter that goes up once a second |
| 0 | Coil | The pump: 1 is on. The PLC's program switches it |

### The overlay call

The app doesn't create the overlay. You make a text overlay once, and the app only changes the text that a **dynamic text modifier** shows. Both parts are in the Overlay API page of the Axis VAPIX documentation: <https://developer.axis.com/vapix/network-video/overlay-api/>.

**The modifier.** In the page's table of overlay modifiers, `#D<index>` is "Dynamic text in an overlay", where `<index>` is optional and picks a dynamic text slot. The *Dynamic text* section says that `text_index` is 1 to 16, and that "a text index for a slot maps text to the modifiers `#D1...#D16`. For example, `text_index=3&text=Hello` means that `Hello` will be mapped to `#D3`."

**The call.** Also from *Dynamic text* (a GET call, security level Operator):

```text
GET /axis-cgi/dynamicoverlay.cgi?action=settext&text=<string>&text_index=<1...16>&camera=<n>
```

| Parameter | Value | What it does |
| --- | --- | --- |
| `action` | `settext` | Sets the dynamic text (`gettext` gets it) |
| `text` | a string | The text to apply |
| `text_index` | 1 to 16 | The slot: its text shows where an overlay has `#D1` to `#D16` |
| `camera` | 1 and up | The video channel. Only needed for devices with more than one |

The documentation gives no answer body for `settext`, so the app trusts the HTTP status: 200 is a success, and anything else is logged as a problem, once.

**The overlay.** A text overlay whose text contains `#D1`. You make it in [Make the overlay](#make-the-overlay). The documentation's own `addText` example uses another modifier (`%c`); that overlay texts expand modifiers is stated in its *Overlay modifiers* section.

## Build, install and run

### Start the PLC

In a terminal, start the simulated PLC and leave it running. It prints its values every second:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh plc
```

It prints one line a second:

```text
A simulated PLC on port 5020: holding register 0 is the tank's level, coil 0 the pump; registers 1 to 3 are the temperature, the flow and a counter. Ctrl+C stops.
level  51 %   pump off   temperature 25.0 C   flow   0   count 0
level  52 %   pump off   temperature 25.2 C   flow   0   count 1
level  53 %   pump off   temperature 25.4 C   flow   0   count 2
```

Find your computer's address as in [lesson 2](../02-modbus-client/README.md#your-computers-address).

### Make the overlay

You do this once, as an operator would. You make a text overlay whose text is `#D1`. There are two ways.

**In the camera's web page.** This is the main way. Go to **Video -> Overlays**, click **+**, and choose **Text**. Type `#D1` as the text, pick a position, and set the other options as you like.

**With a script.** Use the documented `addText` call. This is the way to take when you set up many cameras or want to repeat the setup:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cat > overlay.json <<'JSON'
{
  "apiVersion": "1.0",
  "context": "1",
  "method": "addText",
  "params": { "camera": 1, "text": "#D1", "position": "topLeft", "textColor": "white" }
}
JSON
curl --anyauth -u "$CAM_USER:$CAM_PASS" --header "Content-Type: application/json" \
  --data @overlay.json "http://$CAM/axis-cgi/dynamicoverlay/dynamicoverlay.cgi"
```

The `addText` request is from the documentation's *Add text overlays* example, with the text `#D1`. `cam.sh` has no overlay command, so this one is plain curl.

On our camera, the answer of the `addText` call was:

```json
{"http": 200, "answer": {"apiVersion": "1.7", "context": "1", "data": {"camera": 1, "identity": 1}, "method": "addText"}}
```

![The live view: a dark picture with the overlay text Tank 75 pct  Temp 26.9 C  Flow 0 in the top left corner.](images/live-view.webp)

The live view with the simulated PLC running: a dark picture with the overlay text "Tank 75 pct  Temp 26.9 C  Flow 0" in the top left.

Load your camera settings, build the lesson, and tell the app where the PLC is. Then use the tab for your way of working:

<!-- tabs:install -->
### cam.sh

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/08-plc-overlay
./build.sh
cam.sh install build/Industrial_8_PLC_overlay_1_0_0_aarch64.eap
cam.sh start ind_overlay
cam.sh set ind_overlay PlcAddress 192.168.2.14
cam.sh set ind_overlay PlcPort 5020
cam.sh follow ind_overlay
```

### curl

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/08-plc-overlay
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_8_PLC_overlay_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_overlay"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_overlay.PlcAddress=192.168.2.14&root.Ind_overlay.PlcPort=5020"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_overlay
```
<!-- /tabs -->

The settings and their defaults:

| Setting | Default | Meaning |
| --- | --- | --- |
| `PlcAddress`, `PlcPort`, `UnitId` | (empty), 502, 1 | Where the PLC is |
| `FirstRegister` | 0 | The first holding register to read |
| `PollSeconds` | 1 | How often to ask, 1 to 60 |
| `OverlayText` | `Tank {1} pct  Temp {2} C  Flow {3}` | The text. `{1}` to `{4}` are the registers from `FirstRegister`. The app reads as many registers as the highest number used |
| `Scale1` to `Scale4` | 1, 10, 1, 1 | Each value is divided by its scale: 10 gives one decimal, 100 two, 1000 three |
| `OfflineText` | `PLC offline` | The text while the PLC can't be read |
| `TextIndex` | 1 | Which dynamic text, 1 to 16 (`#D1` to `#D16`) |
| `Channel` | 1 | The video channel of the overlay |

## What you should see

For the logs below, `  Cnt {4}` was added to the end of `OverlayText`, so the PLC's counter shows that the text changes every second. With the simulated PLC running, the app logs this (the host name is trimmed):

```text
2026-12-17T16:57:42.697+01:00 [ INFO    ] ind_overlay[7910]: PLC 192.168.2.12:55797, unit 1, registers from 0 every 1 s; text #D1 on channel 1
2026-12-17T16:57:42.745+01:00 [ INFO    ] ind_overlay[7910]: Connected to the PLC at 192.168.2.12:55797
2026-12-17T16:57:42.749+01:00 [ INFO    ] ind_overlay[7910]: Read 4 register(s) from 0: 52 253 0 0
2026-12-17T16:57:42.954+01:00 [ INFO    ] ind_overlay[7910]: Overlay text #D1 set (values): Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 0
```

If you read the text back with `gettext` one second apart, it shows `Cnt 13`, `Cnt 14`, `Cnt 15`: the text changes every second.

The app logs the first value it reads, and the first overlay call that works. After that it sends the text again only when it changed: with the counter in the text, every second.

**Does it flash?** Look at the live view. The text changes each second, and the overlay does not flash.

## Make it fail on purpose

Stop the simulated PLC with Ctrl+C. The app can't read it, and shows `OfflineText`. Start it again, and the values come back.

On our camera, the app logged this while the PLC was stopped, and then started again:

```text
2026-12-17T17:00:19.488+01:00 [ WARNING ] ind_overlay[5596]: Can't reach the PLC at 192.168.2.12:58123: Could not connect to 192.168.2.12: Connection refused; trying again every 5 s
2026-12-17T17:00:19.526+01:00 [ INFO    ] ind_overlay[5596]: Overlay text #D1 set (PLC offline): PLC offline
2026-12-17T17:00:34.545+01:00 [ INFO    ] ind_overlay[5596]: Connected to the PLC at 192.168.2.12:58123
2026-12-17T17:00:34.547+01:00 [ INFO    ] ind_overlay[5596]: Read 4 register(s) from 0: 52 253 0 4
2026-12-17T17:00:34.587+01:00 [ INFO    ] ind_overlay[5596]: Overlay text #D1 set (values): Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 4
```

While the PLC was stopped, `gettext` answered `{"text": "PLC offline"}`.

If the camera answers the overlay call with anything other than HTTP 200, the app logs the status once, and tries again at the next poll. We have no real log line for this to show you.

What you can see is a refusal by role: the same `settext` call with a viewer account is answered `401 Unauthorized`, and with an operator account `{"message": "Text updated in #D1", "tag": "#D1", "index": 1}`.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), with the text formatting in [`app/format.h`](app/format.h). It starts from lesson 2: the same polling thread, `SharedConfig` and log-once messages.

### 1. A block read

`read_registers()` asks for several registers in one request. Only the count differs from lesson 2:

```cpp
put16(request, static_cast<uint16_t>(config.first_reg));
put16(request, static_cast<uint16_t>(count));
```

The answer holds `2 * count` bytes after the byte count, and the app checks that. `count` is the highest placeholder that `OverlayText` uses, so a text that uses only `{1}` and `{2}` reads two registers.

### 2. The text

`format_text()` in `format.h` replaces `{1}` to `{4}` with the values, each divided by its scale. It has no camera or GLib code, so [`test/format_test.cpp`](test/format_test.cpp) tests it on any computer. For a scale of 10 it prints the whole part, a dot and one decimal with integers, so 253 is exactly `25.3`.

### 3. The overlay call

`Overlay::set_text()` builds the documented URL, escapes the text with `curl_easy_escape()`, and sends it with libcurl to `http://127.0.0.12`, the camera itself. The login is the app's own **VAPIX service account**: the app asks the camera for it over D-Bus (`GetCredentials`, allowed in `manifest.json` under `resources`), and never logs it. The pattern is the one the Occupancy Arm app uses for other VAPIX calls.

```cpp
std::string url = std::string(OVERLAY_URL) + "?action=settext&text_index=" + std::to_string(text_index) +
                  "&camera=" + std::to_string(channel) + "&text=" + escaped;
```

### 4. Only when it changed

`show()` remembers the text that is on the video. It sends a new one only when it differs. A call that fails is not remembered as sent, so the next poll tries again, and the failure is logged once. Text over 512 characters, the documented limit, is cut.

### 5. Which thread

The call blocks (up to 5 seconds), so it runs on the polling thread, never on the main loop and never in a settings callback. The thread tells the main loop what to log with `g_idle_add()`, as in lesson 2.

### How we tested it

The tests are the hub's suite for this app, 10 steps. It installs the app, points it at the simulated PLC, and checks that the app reads four registers in one request. It makes the overlay with the documented `addText` call and sets the text with the app's own account. It sends `settext` as an operator (HTTP 200) and as a viewer (HTTP 401), sets a text with `%` and `#`, stops and starts the PLC, restarts the camera, and takes snapshots. We ran it on 2026-12-17 on an AXIS P1465-LE (AXIS OS 11.11) and an AXIS M3098-LV (AXIS OS 12.11).

The first run failed step 5 on both cameras, because the text from step 4 was still in `#D1`. The suite now waits for the app's text, and the second run passed 10 of 10 on both. The app did not change.

Some things the suite cannot check. It can't return the snapshots, so a person watched the live view of the P1465-LE: the text changed each second, with no flashing. Nobody watched the M3098-LV. An overlay made in the web interface (Video -> Overlays) worked on the P1465-LE. We did not look at what the video shows for `%%` and `##`.

## Try it yourself

1. **The same text with Axoverlay 2.** On AXIS OS 12.10.68 or newer, ARTPEC-7, -8 and -9, an app can draw the text itself with the Axoverlay 2 API (`axoverlay2.h`) instead of calling the camera's VAPIX. Compare the two: what does each need, and does either flash?
2. **A limit that changes the text.** Add settings `LimitAbove` and `LimitText`. When value 1 is above the limit, show `LimitText` (for example `TANK HIGH`) instead of the normal line.
3. **Escape check.** Put `%` and `#` in `OverlayText` and see what the camera shows. The documentation says `%%` and `##` are a `%` and a `#` in overlay text. Does the dynamic text itself get the same treatment? Write down what you see.

> [!WARNING]
> A camera that *writes* to a real PLC can start pumps, motors and valves. This app only reads, and that is by design. Add writes only on equipment you are allowed to control, after the plant's owners agree, and never as the only protection.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories. Try the *Change it* exercise yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/08-plc-overlay/app/main.cpp gets values from the PLC to the video overlay, and why the overlay call runs on the polling thread and not the main loop.
```

**Change it.** This is exercise 2 from *Try it yourself*. In **Agent** mode:

```text
In lessons/08-plc-overlay, add settings LimitAbove and LimitText. When value 1 is above LimitAbove, send LimitText to the overlay instead of the normal line. Then build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The overlay call is still made from the polling thread, and still only when the text changed.
- The new settings are read in `apply_settings()` and are in `manifest.json` and in the list of settings that register callbacks.
- Nothing logs the VAPIX credentials.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
The app logs this:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot (in agent mode, with the GPT-6 Luna model) added `LimitAbove` (default 65535) and `LimitText` (default `Limit exceeded`) to `manifest.json`, read them in `apply_settings()`, and in the polling thread sent `LimitText` instead of the normal line when value 1 was above `LimitAbove`, through the same `show()` call. The build worked the first time. The check list caught one miss: it did not add the two settings to the list of settings that register callbacks, so the app would not read a change to them until it restarts. We installed the changed app on a camera with the simulated PLC and `LimitAbove` set to 60. Up to 60 the overlay showed the normal line, such as `Tank 23 pct  Temp 21.7 C  Flow 120`; above 60 it showed `Limit exceeded`. Then we set `LimitAbove` to 20 while the tank was at 38: the overlay kept showing the values (`Tank 38 pct  Temp 21.6 C  Flow 120`), so the miss was real. After a restart of the app, the new limit worked, and the log said `Overlay text #D1 set (limit): Limit exceeded`. Ask the assistant to fix that, or add the two names to that list yourself.

## If something goes wrong

<details>
<summary><code>The camera refused the overlay call: HTTP 401</code> or <code>403</code></summary>

The camera refused the app's service account. The documentation says the call needs the Operator role, and a plain viewer account gets 401. The app's own account is normally accepted, so we have no real log line for this. If you see it, paste the line in an issue.

</details>

<details>
<summary><code>Could not get a VAPIX account 'ind-overlay'</code></summary>

The camera didn't give the app an account. Check that `manifest.json` still has the `resources` -> `dbus` entry, and that the app was installed, not started by hand.

</details>

<details>
<summary>The overlay call works, but no text shows</summary>

The camera has no text overlay that contains `#D1` (or `#D<TextIndex>`). Make one as in [Make the overlay](#make-the-overlay).

</details>

<details>
<summary><code>Can't reach the PLC at ...</code>, or <code>The PLC refused ...</code></summary>

The same as in [lesson 2](../02-modbus-client/README.md#if-something-goes-wrong).

</details>

## Axis's examples

- The VAPIX [Overlay API](https://developer.axis.com/vapix/network-video/overlay-api/): the dynamic text call and the JSON overlay API used in this lesson.

## Next

The camera reads a PLC over Modbus and shows it on the video. The PLC may speak other protocols: an OPC UA client and an EtherNet/IP tag reader are planned for this track.
