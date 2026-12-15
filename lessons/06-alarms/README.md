---
title: Camera alarms over Modbus
summary: Serve any of the camera's events, such as an input, tampering or a failed disk, to a PLC as Modbus discrete inputs and counters, chosen on a settings page that lists the camera's own events.
time: 1 to 2 hours
needs: Lesson 1; Foundations lesson 3 (events)
code: yes
---

# Lesson 6: Camera alarms over Modbus

## What you'll learn

- How to **subscribe** to any camera event with axevent: its topic, and a filter on its source, such as input port 1
- Where the list of events comes from: the camera's **event service**, the same list its rule editor shows
- How to serve events to a PLC as Modbus **discrete inputs** (the state) and **input registers** (a count)
- Why a **counter** is the safe way to hand a polling PLC an event that only lasts a moment
- How to keep a **register map** a PLC programmer can rely on

## The idea

A camera knows things a plant wants in its alarm list: a door contact on its input opened, someone covered or turned the camera, a disk failed, the network went down, the casing was opened. The camera's own rules can act on these, but a PLC or a SCADA system can't see them.

This app takes any events you choose and serves them over Modbus TCP, as lesson 1 served the camera's readings. Each chosen event gets the next address, from 0:

| Event N | Function | What it holds |
| --- | --- | --- |
| Discrete input N | 2, read discrete inputs | 1 while the event is on, 0 when it's off |
| Input register N | 4, read input registers | How many times it happened, or turned on, since the app started: 0 to 65535, then 0 again |

Some events have a state: an input is open or closed, a disk has failed or not. Others only happen: tampering is a moment, not a state. A PLC asks for its registers now and then, every 100 ms or every few seconds, and can miss a moment completely. So every event also gets a count. The PLC compares it with the count it saw last time: if it went up, the event happened, however short it was.

![1, inside the camera, things happen: an input opens, the view is tampered with, a disk fails. The camera's event system sends an event for each. 2, the app subscribes to the events chosen on its settings page, and keeps each one's state and how many times it happened. 3, its Modbus TCP server serves them: event N's state as discrete input N, its count as input register N. 4, a PLC or SCADA system polls them over port 1502, and never misses an event, because it sees the count go up.](images/how-it-works.webp)

## Build, install and run

Load your camera settings in the terminal, as in the earlier lessons:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

Lesson 1's app uses the same port, 1502, so stop it first.

<!-- tabs:install -->
### cam.sh

```sh
cam.sh stop ind_modbus
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/06-alarms
./build.sh
cam.sh install build/Industrial_6_Alarms_1_0_0_aarch64.eap
cam.sh start ind_alarms
cam.sh follow ind_alarms
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=stop&package=ind_modbus"
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/06-alarms
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_6_Alarms_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_alarms"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_alarms
```
<!-- /tabs -->

## What you should see

The app starts with three events, and logs the register map a PLC programmer needs:

```text
ind_alarms[1084507]: Address 0: Virtual input 1 (state and count, port 1)
ind_alarms[1084507]: Address 1: Live stream accessed (state and count)
ind_alarms[1084507]: Address 2: Camera tampering (count only, channel 1)
ind_alarms[1084507]: Modbus TCP server on port 1502
ind_alarms[1084507]: Live stream accessed is on: count 0
```

A **virtual input** is an input with no wire: you switch it over the camera's API, which makes it the easiest event to try. **Live stream accessed** is on while something watches the camera's video; on the test camera, something was. **Camera tampering** happens when the view is blocked, covered or turned.

## Read it like a PLC

`tools/plant.sh alarms` polls the camera twice a second, as a PLC would, and prints what changed:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh alarms
```

In another terminal (load `camera.env` there too), switch virtual input 1 on and off, twice:

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/virtualinput/activate.cgi?schemaversion=1&port=1"
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/virtualinput/deactivate.cgi?schemaversion=1&port=1"
```

Then cover the camera's lens with your hand, or make its picture dark, for half a minute. On the test camera, the track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) went dark in front of it:

```text
The camera serves 3 events, at addresses 0 to 2.
13:03:36  address 0: state 0, count 0
13:03:36  address 1: state 1, count 0
13:03:36  address 2: state 0, count 0
13:03:39  address 0: state 1, count 1
13:03:42  address 0: state 0, count 1
13:03:45  address 0: state 1, count 2
13:03:48  address 0: state 0, count 2
13:04:12  address 2: state 0, count 1
```

Address 0 follows the virtual input, and counts each time it turns on. Address 2 is tampering: it has no state, so its discrete input stays 0, but its count went up. The camera waited 21 seconds of a dark picture before it called it tampering: its own minimum, 20 seconds on the test camera (the setting `Tampering.T0.MinDuration`). The app logs the same:

```text
ind_alarms[1084507]: 192.168.1.1 connected
ind_alarms[1084507]: Virtual input 1 (port 1) is on: count 1
ind_alarms[1084507]: Virtual input 1 (port 1) is off: count 1
ind_alarms[1084507]: Virtual input 1 (port 1) is on: count 2
ind_alarms[1084507]: Virtual input 1 (port 1) is off: count 2
ind_alarms[1084507]: Camera tampering (channel 1) happened: count 1
```

Tampering needs the camera's tampering detection, with dark images counted for a covered lens: on the test camera, the setting `Tampering.T0.DarkDetectionEnabled` is `yes`. See your camera's user manual for where it is in the web page.

## Choose your own events

Open the app's settings page: in the camera's web page, go to **Apps**, and click **Open** on **Industrial 6 Alarms**. Or go straight to `http://<camera address>/local/ind_alarms/index.html`.

![The settings page. Under Choose an event: the event Device / Input ports / Digital input port, its Port 1 (0), and the name Digital input port, Port 1, with a note that the event has a state, and an Add button. Under The chosen events: a table of addresses 0 Virtual input 1, 1 Live stream accessed and 2 Camera tampering, with what each serves and Up, Down and Remove buttons, and a Save button. Below, the app's latest log lines.](images/page.webp)

The list is the camera's own: the page asks the camera's event service for its events, as its rule editor does, so it shows what this camera has, including the events of apps installed on it. Choose an event, and where it has sources, such as ports, one of them or **Any**. Give it a name for the PLC programmer, add it, and save. Moving or removing an event changes the addresses after it: tell whoever programs the PLC, as you would for any change to a register map.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17, with [`app/html/index.html`](app/html/index.html) as its settings page. The Modbus part is lesson 1's.

### 1. The list of events

The settings page posts one request to the camera's event service, `/vapix/services`, asking `GetEventInstances`. The answer is XML: one element per event, nested by topic, such as `tns1:Device`, then `tnsaxis:IO`, then `VirtualInput`. `loadEvents()` walks it. For each event it notes the topic, its **source**, such as `port`, with the values the camera lists, and whether it has a **state**: a true or false value marked as the event's state.

### 2. One setting for all the events

The page saves the chosen events in one setting, `Events`. Each event is four fields, separated by `|`, and events are separated by `;`:

```text
Virtual input 1|tns1:Device/tnsaxis:IO/VirtualInput|port:int=1|active
```

The name, the topic, the source filter (`port:int=` with no value is any port) and the name of its state (empty for an event that only happens). `parse_alarm()` reads it back in the app. Text is easy to look at, and to set with `cam.sh set` too.

### 3. Subscribing

`subscribe()` turns the topic into keys for axevent, as in Foundations lesson 3, one per level: `topic0` is `Device` in the namespace `tns1`, and so on. A level without a namespace, such as `VirtualInput`, has its parent's, `tnsaxis`. With a source value, the filter is a key of its own, with the value's type:

```cpp
ax_event_key_value_set_add_key_value(set, key, nullptr, &number, AX_VALUE_TYPE_INT, nullptr);
...
ax_event_handler_subscribe(app.events, set, &alarm.subscription, on_event, &app, &error);
```

A new `Events` setting ends the old subscriptions first. `ax_event_handler_unsubscribe()` waits for the main loop, so called on the main loop it blocks the app, for 2 seconds per subscription on our test cameras. `unsubscribe()` uses `ax_event_handler_unsubscribe_and_notify()` instead, which returns at once and calls `on_unsubscribed()` when it's done. AXIS OS 11.11 doesn't have that function, so there the old one runs in a short thread of its own. The line `#pragma weak` lets the app start without the function, and check for it.

An event from an old subscription can still arrive after the change. So `on_event()` looks up its alarm by the subscription's number, and skips an event that has none.

### 4. State and count

`on_event()` runs on the main loop for each event that arrives. An event without a state is counted. An event with one is counted when it turns on. Two details make the numbers right:

- When the app subscribes, the camera reports each event's state as it is now. That isn't a change, so the first report from each source isn't counted.
- With **Any** source, every port reports, so the app keeps each source's state, and the event is on while any of them is.

The count is a 16-bit register, so after 65535 it starts again at 0. A PLC that subtracts the old count from the new one, as 16-bit numbers, gets the right answer across that step too.

### 5. Only reading

`answer()` is lesson 1's, cut down: function 2 reads states, packed 8 to a byte, and function 4 reads counts. An address past the last event gets exception 2, illegal address; any other function, such as a write, exception 1, illegal function. The alarms come from the camera, so a PLC has nothing to write.

### How we tested it

The tests play the PLC with pymodbus, and switch virtual inputs over the camera's API, so they know the right answer each time. They check the register map and its log, states and counts, any port, that a state at the start isn't counted, a new order of events, a setting that isn't name, topic, source and state, and the exceptions. On the AXIS P1465-LE with the track's control panel in front of it, a test makes the panel dark and waits for the camera's tampering alarm, which the app counts. Testing changed the app twice: with any virtual input, the start logged one line for each of 64 inputs, and now logs only those that are on; and a camera that lists its own **Any** for a source, as port -1, made the page offer Any twice, and now offers it once.

## Try it yourself

1. **A door contact.** Wire a switch to the camera's input, or use a camera with an I/O loop, and add **Digital input port**. Open and close it, and watch `plant.sh alarms`.
2. **How long it was on.** Add input registers after the counts, with how many seconds each event has been on in total. A plant uses that for downtime.
3. **Acknowledge.** Many plants want an alarm to stay on until someone acknowledges it. Add a coil for each event (function 5): it turns on with the event, and stays on until the PLC writes 0.
4. **Your own app's event.** Lesson 1 sends a camera event, **Too hot**. Run it on port 1503, and add its event here: one app's event, served by another.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) shows how. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how on_event() in lessons/06-alarms/app/main.cpp decides when to count an event, and why the first report from a source isn't counted.
```

**Change it.** This is exercise 2 from *Try it yourself*. In **Agent** mode:

```text
In lessons/06-alarms, add input registers N to 2N-1 with how many seconds event N has been on in total since the app started, counted on the main loop once a second. Update the register map in the comment at the top of main.cpp and in the README. Build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The new registers are after the counts, so the old addresses stay the same.
- An event without a state stays at 0 seconds.
- `answer()` refuses addresses past the new end with exception 2.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot noticed that `plant.sh alarms` counts the events by their input registers, which the new ones would break, and changed it to count discrete inputs. On our camera, virtual input 1, on for 5 seconds, read `5`, and Live stream accessed, on since the start, `15`.

## If something goes wrong

<details>
<summary><code>Could not listen on port 1502</code></summary>

Lesson 1's app, or something else on the device, already uses the port. Stop it with `cam.sh stop ind_modbus`, or set `Port` to another number. The app keeps running and listens on the new port at once.

</details>

<details>
<summary>An event never changes</summary>

Check the event happens at all: make a rule in the camera's web page with the same event, and an action you can see, such as sending a notification. If the rule fires and the app doesn't, check the source: a camera can number its ports from 0, as the test camera does for its digital input. Choose the source from the list, not by hand.

</details>

<details>
<summary><code>Skipping '...': not name|topic|source|state</code></summary>

The `Events` setting has an entry with a bad topic or source. Choose the events on the settings page, which writes them correctly, or fix the entry by hand.

</details>

<details>
<summary>The PLC gets exception 2</summary>

It asks for more addresses than there are events. The log's `Address` lines, or `plant.sh alarms`, say how many there are.

</details>

## Axis's examples

Axis's own example code for the parts, to compare with:

- [`axevent`](https://github.com/AxisCommunications/acap-native-sdk-examples/tree/main/axevent): sending and subscribing to events; `subscribe_to_events` subscribes to several, as this app does.
- [`modbus-acap`](https://github.com/AxisCommunications/modbus-acap): sends AXIS Object Analytics events over Modbus, as a client or a server, with the libmodbus library.
- [`opc-ua-vmd-events-acap`](https://github.com/AxisCommunications/opc-ua-vmd-events-acap): the same idea over OPC UA: the alarm states of Axis's analytics apps, such as AXIS Object Analytics, as OPC UA values.

## Next

The camera's alarms reach a PLC as bits and counts. In [lesson 7](../07-opcua-alarms/README.md), they reach OPC UA, where alarms have names, times, severities and messages, and a SCADA system's alarm list can show them as they are.
