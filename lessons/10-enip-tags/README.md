---
title: EtherNet/IP tags
summary: Your Axis device reads named tags, such as Tank_Level and Temp, from a ControlLogix PLC over EtherNet/IP, with the libplctag library, and logs the values when they change.
time: 60 to 90 minutes
needs: Lesson 2
code: yes
---

# Lesson 10: EtherNet/IP tags

## What you'll learn

- How a **ControlLogix** PLC keeps its values in named **tags** with a **data type** (DINT, REAL, BOOL), and how to ask for a tag by name
- What **EtherNet/IP** and **CIP** are, and what the **path** `1,0` is
- How to build a library from source in the `Dockerfile`, at a fixed version, and link it into the app
- How to tell a problem with one tag from a problem with the PLC

## The idea

In lesson 2 you asked a PLC for a register by its number. Rockwell's ControlLogix PLCs don't work that way. A programmer gives each value a **name** and a **type**, such as `Tank_Level` (a DINT, a 32-bit whole number), `Temp` (a REAL, a floating-point number) or `Pump` (a BOOL, on or off), and a SCADA system asks for the tag by its name. The protocol is **CIP**, carried over **EtherNet/IP** on TCP port **44818**. It has many parts, and unlike Modbus in lessons 1 and 2, it isn't practical to write from the specification. So this lesson uses a library, **libplctag**, which speaks the protocol for you.

The app reads the tags named in its `Tags` setting every `PollSeconds`, and writes one line to the log when a value has changed. It only reads. It never writes a tag.

| Setting | Meaning |
| --- | --- |
| `PlcAddress` | The PLC's IP address |
| `PlcPort` | 44818, the EtherNet/IP port |
| `Path` | The route to the PLC's CPU. `1,0` means: through the backplane (`1`) to slot 0 (`0`), where a ControlLogix's CPU usually sits |
| `Tags` | `NAME:TYPE` entries, separated by `;`. TYPE is `DINT`, `REAL` or `BOOL` |
| `PollSeconds` | How often to ask, 1 to 60 |

You don't need a PLC: `tools/plant.sh enip` runs libplctag's own test program, `ab_server`, which answers like a ControlLogix, with four tags. A small script plays the PLC's program by changing them once a second, the same tank as in lesson 2:

| Tag | Type | Holds |
| --- | --- | --- |
| `Tank_Level` | DINT | The tank's level in %. It fills by 1 % a second; the pump empties it by 2 % a second |
| `Temp` | REAL | The temperature in degrees C |
| `Pump` | BOOL | The pump. The program switches it on at 90 % and off at 20 % |
| `Counter` | DINT | Goes up once a second |

> [!IMPORTANT]
> This lesson was run only against that simulated PLC, not against a real ControlLogix. A real PLC has its own tag names, its own security settings and its own limits on how many connections it accepts. Test on a spare PLC or with the plant's owners before you point the device at a real one.

![1, the settings PlcAddress, PlcPort, Path and Tags go to the main loop, which hands them to the polling thread. 2, every PollSeconds the polling thread asks the simulated ControlLogix from plant.sh enip, or a real PLC, for each tag by name with libplctag, over EtherNet/IP on port 44818, and gets the value and its type back. 3, the thread writes the values to the system log whenever one has changed.](images/how-it-works.webp)

## 1. Start the PLC

In a terminal, start the simulated ControlLogix and leave it running. The first run builds libplctag's test program from source, which takes a few minutes. After that it starts at once.

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh enip
```

```text
A simulated ControlLogix on port 44818, path 1,0: Tank_Level (DINT), Temp (REAL), Pump (BOOL), Counter (DINT). Ctrl+C stops.
Tank_Level  51   Temp 25.0   Pump off   Counter 0
Tank_Level  52   Temp 25.2   Pump off   Counter 1
```

It listens on port **44818** of your computer, and the device reaches it there. Find your computer's address as in [lesson 2](../02-modbus-client/README.md#your-computers-address). The examples use `192.168.2.14`; use yours.

## 2. Build, install and run

In a second terminal, load your camera settings, build the lesson, and tell the app where the PLC is:

<!-- tabs:install -->
### cam.sh

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/10-enip-tags
./build.sh
cam.sh install build/Industrial_10_EtherNet-IP_tags_1_0_0_aarch64.eap
cam.sh start ind_enip
cam.sh set ind_enip PlcAddress 192.168.2.14
cam.sh follow ind_enip
```

### curl

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/10-enip-tags
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_10_EtherNet-IP_tags_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_enip"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_enip.PlcAddress=192.168.2.14"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_enip
```
<!-- /tabs -->

The first build also builds libplctag, so it takes a few minutes. The other settings keep their defaults: port 44818, path `1,0`, the four tags, once a second.

## What you should see

The app logs this:

```text
ind_enip[322770]: PLC (not set):44818, path 1,0, 4 tag(s) every 1 s
ind_enip[322770]: Set PlcAddress to the PLC's address
ind_enip[322770]: PLC 192.168.2.12:44818, path 1,0, 4 tag(s) every 1 s
ind_enip[322770]: Connected to the PLC at 192.168.2.12:44818
ind_enip[322770]: Tank_Level 56, Temp 26, Pump off, Counter 5
ind_enip[322770]: Tank_Level 57, Temp 26.2, Pump off, Counter 6
ind_enip[322770]: Tank_Level 58, Temp 26.4, Pump off, Counter 7
ind_enip[322770]: Tank_Level 59, Temp 26.6, Pump off, Counter 8
ind_enip[322770]: Tank_Level 60, Temp 26.7, Pump off, Counter 9
```

The app logs its settings, and tells you that `PlcAddress` isn't set yet. Once it is, the app connects and logs one line with all four tags. The next line comes when a value has changed. Here `Counter` goes up every second, so you get a line every second. Real tags don't all change like that: with only `Tank_Level` in `Tags`, the app logs only when the level moves. Note that `Temp` is logged as `26`, not `26.0`: the app prints up to 7 digits, about what a REAL holds, and leaves out zeros at the end.

## 3. Make it fail on purpose

PLCs don't have the tag you ask for, and PLCs go away. Try both. First ask for a tag the PLC doesn't have, and for a type the app doesn't know:

<!-- tabs:fail -->
### cam.sh

```sh
cam.sh set ind_enip Tags 'Tank_Level:DINT;Nope:DINT;Pump:BOOL;Level:INT'
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_enip.Tags=Tank_Level:DINT;Nope:DINT;Pump:BOOL;Level:INT"
```
<!-- /tabs -->

```text
ind_enip[322770]: Tags: Level has type "INT"; use DINT, REAL or BOOL
ind_enip[322770]: PLC 192.168.2.12:44818, path 1,0, 3 tag(s) every 1 s
ind_enip[322770]: Can't open tag Nope: PLCTAG_ERR_BAD_PARAM
ind_enip[322770]: Connected to the PLC at 192.168.2.12:44818
ind_enip[322770]: Tank_Level 56, Pump on
ind_enip[322770]: Tank_Level 55, Pump on
ind_enip[322770]: Tank_Level 54, Pump on
ind_enip[322770]: Tank_Level 53, Pump on
ind_enip[322770]: Tank_Level 52, Pump on
```

`Level:INT` is refused when the setting is read, because the app knows DINT, REAL and BOOL only. `Nope` is a valid entry, but the PLC says no. The other tags carry on: the app logs `Can't open tag Nope` once, tries it again every 5 seconds, and reads `Tank_Level` and `Pump` every second. The line has no `Nope`, because there is no value to show.

Then stop the simulated PLC with Ctrl+C, wait a few seconds, and start it again:

```text
ind_enip[322770]: Tank_Level 74, Pump on
ind_enip[322770]: Tank_Level 73, Pump on
ind_enip[322770]: Tank_Level 72, Pump on
ind_enip[322770]: Lost the PLC: PLCTAG_ERR_TIMEOUT
ind_enip[322770]: Can't reach the PLC at 192.168.2.12:44818: PLCTAG_ERR_TIMEOUT; trying again every 5 s
ind_enip[322770]: Connected to the PLC at 192.168.2.12:44818
ind_enip[322770]: Tank_Level 0, Pump off
ind_enip[322770]: Tank_Level 51, Pump off
ind_enip[322770]: Tank_Level 52, Pump off
ind_enip[322770]: Tank_Level 53, Pump off
ind_enip[322770]: Tank_Level 54, Pump off
```

The app notices the PLC is gone (`Lost the PLC`), then tries to connect again and logs the problem once, not every 5 seconds. When the PLC is back, the app carries on by itself. The simulated PLC starts with all its tags at 0 for a moment, which is why you see `Tank_Level 0` before its script writes the first value. Put `Tags` back to its default when you are done:

<!-- tabs:restore -->
### cam.sh

```sh
cam.sh set ind_enip Tags 'Tank_Level:DINT;Temp:REAL;Pump:BOOL;Counter:DINT'
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_enip.Tags=Tank_Level:DINT;Temp:REAL;Pump:BOOL;Counter:DINT"
```
<!-- /tabs -->

## How the code works

The app is [`app/main.cpp`](app/main.cpp), built on the same plan as lesson 2: a polling thread that may wait on the network, and settings that arrive on the main loop. This lesson keeps the parts that are the same short, and shows what is new.

### 1. Building libplctag

The ACAP SDK has no EtherNet/IP library, so the [`Dockerfile`](Dockerfile) builds libplctag from source: a fixed version, checked against its SHA-256 checksum, so you always get the code that was tested. The result is a static library, `libplctag_static.a`, which the linker copies into the app. Nothing extra is installed on the device.

```dockerfile
ARG LIBPLCTAG_VERSION=2.7.3
ARG LIBPLCTAG_SHA256=e7d4b6571c1e71ab64daecb933a053feb3f898a5397b80e72363b9dc90e7aae4
RUN curl -fsSL -o libplctag.tar.gz "https://github.com/libplctag/libplctag/archive/refs/tags/v$LIBPLCTAG_VERSION.tar.gz" && \
    echo "$LIBPLCTAG_SHA256  libplctag.tar.gz" | sha256sum -c - && \
    tar -xzf libplctag.tar.gz
```

libplctag can be used under either of two licenses. This package uses the Mozilla Public License 2.0, and the `Dockerfile` adds its text to the package's `LICENSE` file, after the app's own, because the device shows only that file. The `Makefile` links the library with `-lplctag_static`.

### 2. A tag is a text with attributes

In libplctag, you describe a tag with one string of `name=value` pairs, separated by `&`, and ask the library to create it:

```cpp
std::string attributes = "protocol=ab-eip&plc=controllogix&gateway=" + config.address + ":" +
                         std::to_string(config.port) + "&path=" + config.path + "&name=" + tag.spec.name;
int32_t handle = plc_tag_create(attributes.c_str(), TIMEOUT_MS);
```

`protocol=ab-eip` and `plc=controllogix` say which protocol and which kind of PLC. `gateway` is where to connect, `path` is the route to the CPU, and `name` is the tag. `plc_tag_create()` waits up to `TIMEOUT_MS` (2 seconds) for the connection and the tag, and returns a **handle**, a number that stands for the tag in the other calls, or a negative error code.

Because `&` and `=` mean something in this string, the app refuses them in the address and the path, and accepts only letters, digits, `_`, `.`, `:`, `[` and `]` in a tag name (`valid_name()`). Otherwise a setting like `Tank_Level&path=9,9` could change where the app connects.

### 3. Read, then ask for the value

```cpp
int status = plc_tag_read(tag.handle, TIMEOUT_MS);
...
plc_tag_get_int32(tag.handle, 0)    // a DINT
plc_tag_get_float32(tag.handle, 0)  // a REAL
plc_tag_get_uint8(tag.handle, 0)    // a BOOL: 0 is off
```

`plc_tag_read()` asks the PLC and waits for the answer. The data then sits in the tag's buffer in your app, and the `plc_tag_get_...()` functions read it. The second argument is the offset in bytes, 0 for a single value.

You must call the function for the type the tag has, which is why `Tags` has `NAME:TYPE`. libplctag doesn't stop you from calling the wrong one: the same bytes then make another number, which looks real and is wrong. But the PLC sends the type along, as a number, and libplctag keeps it. So `type_matches()` compares it with the type in `Tags` first:

```cpp
plc_tag_get_byte_array_attribute(tag.handle, "raw_tag_type_bytes", type, sizeof(type))
...
return type[0] == 0xC4;  // a DINT
```

### 4. A tag problem, or a PLC problem

libplctag gives a negative status for every problem, and `plc_tag_decode_error()` turns it into text such as `PLCTAG_ERR_TIMEOUT`. Some statuses mean this tag is wrong, and others that the PLC or the network is:

```cpp
static bool is_connection_problem(int status) {
    switch (status) {
        case PLCTAG_ERR_TIMEOUT:
        case PLCTAG_ERR_BAD_CONNECTION:
        ...
            return true;
        default:
            return false;
    }
}
```

A tag problem is logged once, and that tag is skipped and tried again every `RETRY_S`; the other tags keep their one-second rhythm. A connection problem means the PLC is gone: the app closes every tag with `plc_tag_destroy()`, logs it once, and starts again from the connection after `RETRY_S`. Our simulated PLC answers a missing tag with `PLCTAG_ERR_BAD_PARAM`. A real PLC may use another status, such as `PLCTAG_ERR_NOT_FOUND`, or `PLCTAG_ERR_OUT_OF_BOUNDS` for an array index past the end. That is why the function lists the connection's problems and not the tag's: whatever else the PLC says about a tag, it did answer.

### 5. The thread and the settings

As in lesson 2, `poll_plc()` runs on a thread of its own, and `SharedConfig` hands it the settings with a mutex. When a setting changes, the thread closes its tags and opens them again with the new ones. Unlike lesson 2, this thread only writes to the log: there is no event, so nothing is handed to the main loop. `syslog()` can be called from any thread.

## Try it yourself

1. **Confirm.** Set `Tags` to `Tank_Level:DINT` only. The app now logs only when the level changes. Then set `PollSeconds` to 5: how often does the log change now?
2. **Wrong type.** Set `Tags` to `Tank_Level:REAL`. The simulated PLC holds a DINT. What does the app log? Now let `type_matches()` always return `true`, build and install again. On our camera, the app then logged tiny numbers such as `Tank_Level 6.02558e-44`, and no error: the same bytes, read as the wrong type. Undo the change, and set the tag back to DINT.
3. **Deadband.** `Temp` changes a little all the time. Add a setting `Deadband`, and log a REAL tag again only when it moves by more than that from the value last logged.
4. **Show it on the video.** Lesson 8 puts PLC values on the video as text. Replace its Modbus reading with this lesson's tag reading.

> [!WARNING]
> This app only reads tags. A device that *writes* tags in a real PLC can start pumps, motors and valves. Do that only on equipment you are allowed to control, as in the warning in lesson 2.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories and shows how to review what it does; the prompts work in other AI assistants too. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/10-enip-tags/app/main.cpp reads a tag from the PLC with libplctag, and how it tells a problem with one tag from a problem with the PLC. Name the functions involved.
```

**Change it.** This is exercise 3 from *Try it yourself*. In **Agent** mode:

```text
In lessons/10-enip-tags, add a setting Deadband, a number with decimals that defaults to 0. A REAL tag is logged again only when it differs from the value last logged by more than Deadband. Then build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The new setting is in `manifest.json` and in the list of settings that call `on_param_changed()`, and the thread gets it through `SharedConfig`, not from `ax_parameter_get()`.
- With `Deadband` 0 the app logs exactly as before.
- Set `Tags` to `Temp:REAL;Pump:BOOL` and `Deadband` to 0.5: the log line for `Temp` changes in steps of about 0.5, not every second.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
The build fails with this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Claude's change built and worked without a fix from us. With `Temp:REAL;Pump:BOOL` and a `Deadband` of 0.5, our camera logged a falling `Temp` as 28.7, 28.1, 27.4, 26.7 and 26.1, every three to six seconds instead of every second. The deadband counts from the value last logged, so a slow drift still shows. When the pump switched on, the line had the new `Temp` too, although it had moved by only 0.1: all tags share one line, and Claude explained that it chose this so the log never shows an old value. `Deadband` is a `string` in the manifest, because the `int` type has no decimals, so the app itself checks that it is a number.

## If something goes wrong

<details>
<summary><code>Can't reach the PLC at ...: PLCTAG_ERR_TIMEOUT</code></summary>

Nothing answers at that address and port, or something drops the connection. Check that `plant.sh enip` runs, that `PlcAddress` is your computer's address on the network, not `localhost` or `127.0.0.1` (on the Axis device, those mean the device itself), and that your firewall allows incoming connections on port 44818.

</details>

<details>
<summary><code>Can't open tag ...: PLCTAG_ERR_BAD_PARAM</code> or <code>PLCTAG_ERR_NOT_FOUND</code></summary>

The PLC has no tag with that name. Check the name in the PLC's programming software, letter for letter. A tag that belongs to one program, not to the whole PLC, has a longer name, such as `Program:MainProgram.Tank_Level`. The app accepts that form, and splits the entry at the last colon: `Program:MainProgram.Tank_Level:DINT`. We haven't tried program tags, because the simulated PLC has only global ones.

If every tag has this problem, check `Path` too: libplctag uses `PLCTAG_ERR_BAD_PARAM` also when the PLC says that the slot isn't there.

</details>

<details>
<summary><code>Tags: ... has type "INT"; use DINT, REAL or BOOL</code></summary>

The app knows three types. Add one in `parse_tags()` and `read_tags()`: INT, for example, is read with `plc_tag_get_int16()`.

</details>

<details>
<summary><code>Can't read tag ...: it has another type in the PLC</code></summary>

The type in `Tags` isn't the tag's real type. Check it in the PLC's programming software.

</details>

<details>
<summary>The build stops with an error from libplctag's own code</summary>

The `Dockerfile` builds libplctag with the SDK's compiler, which warns about one line in its `debug.c`. The build turns that one warning back into a warning (`-Wno-error=format-security`). If a newer SDK stops the build for another warning, check that line in the `Dockerfile` first.

</details>

## Next

Your Axis device now reads a PLC in three ways: registers by number over Modbus, nodes over OPC UA, and tags by name over EtherNet/IP. This is the last lesson of the track so far. To show tag values on the video, take the app from [lesson 8](../08-plc-overlay/README.md) and replace its Modbus reading with this lesson's tag reading (exercise 4 in *Try it yourself*).
