---
title: PLC values on the video
summary: The camera reads several PLC values in one Modbus request and shows them as one line of text on the video, with the camera's dynamic text, once a second.
time: 60 to 90 minutes
needs: Lesson 2
code: yes
---

# Lesson 8: PLC values on the video

> [!IMPORTANT]
> **Device-tested, with open items.** The hub's `ind_overlay` suite (10 steps) ran on 2026-12-17 on an AXIS P1465-LE (AXIS OS 11.11) and on an AXIS M3098-LV (AXIS OS 12.11). All 10 steps passed on both cameras. The logs and answers below are from the saved files of those runs. On 2026-12-18 a person watched the live view of the P1465-LE: no flashing.

## What you'll learn

- How to read **several PLC values in one Modbus request**, and scale them (253 means 25.3)
- How to turn them into **one line of text**, and put it on the video with the camera's **dynamic text**
- How to send the text **only when it changed**, and show a different text when the PLC goes away
- How a call to the camera's own VAPIX API works from inside an app, with the app's **own service account**

## The idea

Lesson 2 turned one PLC value into a camera event. A plant operator watching the video often wants the values themselves next to the picture: the tank level, the temperature, the flow. The camera can burn them into the video, so every recording has them.

This app reads up to four holding registers from a PLC every `PollSeconds`, in **one** request (function 3 with a count of up to 4). It fills a text such as `Tank 52 pct  Temp 25.3 C  Flow 0` and sends it to the camera's **dynamic text**. When the PLC goes away, it sends `PLC offline`, so nobody trusts an old number.

The app only reads from the PLC. It never writes.

Why dynamic text, and not a new overlay each time? In a real demo, on AXIS OS 11.11 (an AXIS P1465-LE), the overlay API (`setText` in the JSON API) flashed the overlay every second it was updated. A text overlay that contains the modifier `#D`, filled with `dynamicoverlay.cgi?action=settext`, did not flash. That is what we saw in that demo. This lesson's tests did not check the flashing: it needs a person to look at the live view (see the open items at the end).

You don't need a PLC: `tools/plant.sh plc` runs a simulated one. The register map is lesson 2's, with three more registers:

| Address | Type | Holds |
| --- | --- | --- |
| 0 | Holding register | The tank's level in %, 0 to 100 |
| 1 | Holding register | The temperature in tenths of a degree C (253 is 25.3 C) |
| 2 | Holding register | The flow in liters a minute: 0 while the pump is off, 120 while it is on |
| 3 | Holding register | A counter that goes up once a second |
| 0 | Coil | The pump: 1 is on. The PLC's program switches it |

## The overlay call

The app doesn't create the overlay. An operator makes a text overlay once, and the app only changes the text that a **dynamic text modifier** shows. Both parts are in the Overlay API page of the Axis VAPIX documentation: <https://developer.axis.com/vapix/network-video/overlay-api/>.

**1. The modifier.** In the page's table of overlay modifiers, `#D<index>` is "Dynamic text in an overlay", where `<index>` is optional and picks a dynamic text slot. The *Dynamic text* section says that `text_index` is 1 to 16, and that "a text index for a slot maps text to the modifiers `#D1...#D16`. For example, `text_index=3&text=Hello` means that `Hello` will be mapped to `#D3`."

**2. The call.** Also from *Dynamic text* (a GET call, security level Operator):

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

**3. The overlay.** A text overlay whose text contains `#D1`, made by an operator in the camera's overlay settings, or with the JSON API's `addText` (also in the documentation: `POST /axis-cgi/dynamicoverlay/dynamicoverlay.cgi`, with the text in `params.text`). The documentation's own `addText` example uses another modifier (`%c`); that overlay texts expand modifiers is stated in its *Overlay modifiers* section.

> [!NOTE]
> **Device-tested (2026-12-17).** The hub's suite passed all 10 steps on an AXIS P1465-LE (AXIS OS 11.11) and an AXIS M3098-LV (AXIS OS 12.11). Per step, on both cameras:
>
> - The app connected to the simulated PLC and read four registers in one request.
> - The overlay made with the documented `addText` call and the text `#D1` was created and listed.
> - The app's `settext` call, with its own service account, was answered with HTTP 200, and no refusal was logged.
> - An operator account's `settext` call was answered with HTTP 200, and a viewer account's call with HTTP 401. So **Operator is the lowest role that works**, as the documentation says.
> - A text with `%` and `#` was logged as set and answered 200. `gettext` returned it unchanged (`100%%` and `##x` stay as sent). What the video shows for it was not checked: a person has to look at the `06` snapshot.
> - With the PLC stopped, the app showed `OfflineText`. With it started again, the values came back.
> - After a camera restart, the app started again and the text came back.
> - Three snapshots one second apart were taken. The hub can not return them. Instead, a person watched the live view of the P1465-LE: no flashing (see [step 3](#3-build-install-and-run)). The M3098-LV was not watched.

## 1. Start the PLC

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

## 2. Make the overlay, once

You do this once, as an operator would. Make a text overlay whose text is `#D1` with the documented `addText` call. The tests made it this way on both cameras. You can also add a text overlay with `#D1` in the camera's web page, but that way was not tested.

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

The `addText` request is from the documentation's *Add text overlays* example, with the text `#D1`. On both test cameras the overlay was created and listed. `cam.sh` has no overlay command, so this one is plain curl.

The answer of the `addText` call, on the P1465-LE (AXIS OS 11.11):

```json
{"http": 200, "answer": {"apiVersion": "1.7", "context": "1", "data": {"camera": 1, "identity": 1}, "method": "addText"}}
```

On the M3098-LV (AXIS OS 12.11) it was the same, with `"apiVersion": "1.10"`. The overlay's `identity` is 1 on both.

![The live view of the P1465-LE: a dark picture with the overlay text Tank 75 pct  Temp 26.9 C  Flow 0 in the top left corner.](images/live-view.webp)

The live view of the P1465-LE (AXIS OS 11.11) on 2026-12-18, with the simulated PLC running. The picture is dark; the text is the overlay.

## 3. Build, install and run

Load your camera settings, build the lesson, and tell the app where the PLC is:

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

The log of the app on the P1465-LE (AXIS OS 11.11), with the simulated PLC running (the host name is trimmed):

```text
2026-12-17T16:57:42.697+01:00 [ INFO    ] ind_overlay[7910]: PLC 192.168.2.12:55797, unit 1, registers from 0 every 1 s; text #D1 on channel 1
2026-12-17T16:57:42.745+01:00 [ INFO    ] ind_overlay[7910]: Connected to the PLC at 192.168.2.12:55797
2026-12-17T16:57:42.749+01:00 [ INFO    ] ind_overlay[7910]: Read 4 register(s) from 0: 52 253 0 0
2026-12-17T16:57:42.954+01:00 [ INFO    ] ind_overlay[7910]: Overlay text #D1 set (values): Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 0
```

On the M3098-LV (AXIS OS 12.11) the same four lines came, with the last one `Overlay text #D1 set (values): Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 0`. Reading the text back with `gettext` one second apart gave `Cnt 13`, `Cnt 14`, `Cnt 15` (P1465-LE): the text changes every second.

The app logs the first value it reads, and the first overlay call that works. After that it sends the text again only when it changed: with the counter in the text, every second.

**Does it flash?** On 2026-12-18 a person watched the live view of the P1465-LE (AXIS OS 11.11) with the simulated PLC running. It looked good, with no flashing. Nobody watched the live view of the M3098-LV (AXIS OS 12.11).

## 4. Make it fail on purpose

Stop the simulated PLC with Ctrl+C. The app can't read it, and shows `OfflineText`. Start it again, and the values come back:

The log on the M3098-LV (AXIS OS 12.11) with the PLC stopped, and then started again:

```text
2026-12-17T17:00:19.488+01:00 [ WARNING ] ind_overlay[5596]: Can't reach the PLC at 192.168.2.12:58123: Could not connect to 192.168.2.12: Connection refused; trying again every 5 s
2026-12-17T17:00:19.526+01:00 [ INFO    ] ind_overlay[5596]: Overlay text #D1 set (PLC offline): PLC offline
2026-12-17T17:00:34.545+01:00 [ INFO    ] ind_overlay[5596]: Connected to the PLC at 192.168.2.12:58123
2026-12-17T17:00:34.547+01:00 [ INFO    ] ind_overlay[5596]: Read 4 register(s) from 0: 52 253 0 4
2026-12-17T17:00:34.587+01:00 [ INFO    ] ind_overlay[5596]: Overlay text #D1 set (values): Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 4
```

`gettext` answered `{"text": "PLC offline"}` while the PLC was stopped. The P1465-LE did the same (`PLC offline`, then `Tank 52 pct  Temp 25.3 C  Flow 0  Cnt 6` after the restart).

If the camera ever answers the overlay call with anything other than HTTP 200, the app logs the status once, and tries again at the next poll.

In the tests the app's own call was never refused, so there is no real log line to show here. What the tests did show: the same `settext` call with a viewer account got HTTP 401, and with an operator account HTTP 200, on both cameras.

What we have is a refusal by role: on both cameras the same `settext` call with a viewer account was answered `401 Unauthorized`, and with an operator account `{"message": "Text updated in #D1", "tag": "#D1", "index": 1}`.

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

**What it did when we ran it** (2026-12-18, GitHub Copilot agent with the GPT-6 Luna model): it added `LimitAbove` (default 65535) and `LimitText` (default `Limit exceeded`) to `manifest.json`, read them in `apply_settings()`, and in the polling thread sent `LimitText` instead of the normal line when value 1 was above `LimitAbove`, through the same `show()` call. The build worked the first time. The check list caught one miss: it did not add the two settings to the list of settings that register callbacks, so the app would not read a change to them until it restarts (we read this in the code; we did not install the changed app). Ask it to fix that, or add the two names to that list yourself.

## If something goes wrong

<details>
<summary><code>The camera refused the overlay call: HTTP 401</code> or <code>403</code></summary>

The app's service account was refused. The documentation says the call needs the Operator role. On both test cameras the app's service account was not refused (no refusal in the log), and a plain viewer account got 401; paste the log line in an issue if you see it.

</details>

<details>
<summary><code>Could not get a VAPIX account 'ind-overlay'</code></summary>

The camera didn't give the app an account. Check that `manifest.json` still has the `resources` -> `dbus` entry, and that the app was installed, not started by hand.

</details>

<details>
<summary>The overlay call works, but no text shows</summary>

The camera has no text overlay that contains `#D1` (or `#D<TextIndex>`). Make one as in step 2.

</details>

<details>
<summary><code>Can't reach the PLC at ...</code>, or <code>The PLC refused ...</code></summary>

The same as in [lesson 2](../02-modbus-client/README.md#if-something-goes-wrong).

</details>

## Axis's examples

- The VAPIX [Overlay API](https://developer.axis.com/vapix/network-video/overlay-api/): the dynamic text call and the JSON overlay API used in this lesson.

## Device tests: results and what is open

Run on 2026-12-17 with the hub's `ind_overlay` suite on an AXIS P1465-LE (AXIS OS 11.11) and an AXIS M3098-LV (AXIS OS 12.11). The first run failed step 5 on both cameras, because the text from step 4 was still in `#D1`. The suite now waits for the app's text, and the second run passed 10 of 10 on both.

1. Install, set the PLC, and read the log: **done on both**. The app read four registers.
2. Does `settext` return HTTP 200 with the app's service account? **Yes on both.** No refusal was logged.
3. Does `#D1` in an overlay made with `addText` show the text? **The text was set and read back with `gettext` on both.** An overlay made in the web interface was **not tested**.
4. Does the text change once a second without flashing? `gettext` showed a new counter each second on both cameras. A person watched the live view of the P1465-LE (AXIS OS 11.11): it looked good, with no flashing. Nobody watched the M3098-LV (AXIS OS 12.11).
5. What does the camera show for `%` and `#`? **Open for the video.** The call was answered 200 on both, and `gettext` returned `Tank 52% #1 100%% ##x 17` (P1465-LE) and `... 16` (M3098-LV), so the camera stores the text as sent. What the video shows for `%%` and `##` needs a person to look at the `06` snapshot.
6. Stop and start `plant.sh plc`: **the offline text showed and the values came back, on both.**
7. Does the text survive a camera restart? **The text was there again after the restart on both.** The app log after the restart shows a new process (`ind_overlay[1825]` on the P1465-LE, `[1822]` on the M3098-LV) that connected and set the text, so the app sent it again.
8. Which role does `settext` need? **Operator.** The operator account got HTTP 200 and the viewer account got HTTP 401, on both cameras.

## Next

The camera reads a PLC over Modbus and shows it on the video. The PLC may speak other protocols: an OPC UA client and an EtherNet/IP tag reader are planned for this track.
