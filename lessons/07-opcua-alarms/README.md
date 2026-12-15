---
title: Camera alarms over OPC UA
summary: Serve the camera's events as real OPC UA alarms, with a time, a severity and a message, that stay on a SCADA system's alarm list until an operator acknowledges them.
time: 1 to 2 hours
needs: Lessons 3 and 6
code: yes
---

# Lesson 7: Camera alarms over OPC UA

## What you'll learn

- What OPC UA **Alarms and Conditions** are, and how they differ from a value or a plain event
- How an alarm lives: **active** while its cause is on, **acknowledged** by an operator, and **retained** on the alarm list until both are done
- How to make each camera event an **OffNormalAlarm** with open62541, with its own **severity**
- How a client finds the alarms that are already on the list: **ConditionRefresh**
- Why open62541 needs its **full address space** for alarms, and what that costs

## The idea

Lesson 6 gave a PLC the camera's events as bits and counts. That is what a PLC wants. An operator at a SCADA system wants something else: an **alarm list**. Each line is an alarm with a time, a severity and a message. It stays on the list until someone has seen it and acknowledged it, even if its cause has gone away, so nothing that happened at night is lost by the morning.

OPC UA has this built in, as **Alarms and Conditions** (A&C). Lesson 3's variables were values a client reads or watches. An alarm is a node too, but it also sends an **event** each time it changes, with all its fields: its name, time, severity, message, and its states. A SCADA system subscribes to these events and builds its list from them.

This app takes the events you choose, as lesson 6 did, and makes each one an alarm of the **Camera** object:

```text
Objects
└── Camera                    the source of the alarms
    ├── Virtual input 1       OffNormalAlarm, severity 500
    ├── Live stream accessed  OffNormalAlarm, severity 200
    └── Camera tampering      OffNormalAlarm, severity 800
```

An alarm has two states that matter, and a third that follows from them:

| State | Means | Changed by |
| --- | --- | --- |
| **Active** | its event is on now | the camera's event |
| **Acked** | an operator has seen it | the operator, with the method Acknowledge |
| **Retain** | it's on the alarm list | the app: true until it is inactive and acknowledged |

An event without a state, such as tampering, has no "off": the app raises its alarm and ends it at once. It stays on the list until someone acknowledges it.

**Severity** is how serious the alarm is, from 1 to 1000. A SCADA system sorts and colors its list by it. The settings page offers Low (200), Medium (500) and High (800).

![1, the camera's event system sends an event: an input turns on, the view is tampered with. 2, the app has made each chosen event an OPC UA alarm of the Camera object, and changes it: active, and back. 3, the OPC UA server sends an event for each change, with the alarm's time, severity, message and states. 4, a SCADA system shows the alarm in its list, and the operator acknowledges it, which calls the alarm's Acknowledge method. Once inactive and acknowledged, the alarm leaves the list.](images/how-it-works.webp)

## Build, install and run

Load your camera settings in the terminal, as in the earlier lessons:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

Lessons 3, 4 and 5 use the same port, 4840, so stop them first. The first build takes about two minutes longer than lesson 3's: it builds open62541 with alarms (see [Why the build is bigger](#why-the-build-is-bigger)).

<!-- tabs:install -->
### cam.sh

```sh
cam.sh stop ind_opcua
cam.sh stop ind_light
cam.sh stop ind_gauge
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/07-opcua-alarms
./build.sh
cam.sh install build/Industrial_7_OPC_UA_alarms_1_0_0_aarch64.eap
cam.sh start ind_uaalarms
cam.sh follow ind_uaalarms
```

### curl

```sh
for app in ind_opcua ind_light ind_gauge; do
  curl --anyauth -u "$CAM_USER:$CAM_PASS" \
    "http://$CAM/axis-cgi/applications/control.cgi?action=stop&package=$app"
done
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/07-opcua-alarms
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_7_OPC_UA_alarms_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_uaalarms"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_uaalarms
```
<!-- /tabs -->

## What you should see

The app starts with three alarms, one for each event it has by default:

```text
ind_uaalarms[1263348]: open62541: AccessControl: Unconfigured AccessControl. Users have all permissions.
ind_uaalarms[1263348]: open62541: x509 Certificate Authentication configured, but no encrypting SecurityPolicy. This can leak credentials on the network.
ind_uaalarms[1263348]: OPC UA server at opc.tcp://<camera>:4840, namespace https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial
ind_uaalarms[1263348]: Alarm: Virtual input 1 (severity 500, on and off)
ind_uaalarms[1263348]: Alarm: Live stream accessed (severity 200, on and off)
ind_uaalarms[1263348]: Alarm: Camera tampering (severity 800, happens)
```

The two warnings are lesson 3's: anyone who can reach the port may read, write and acknowledge, and nothing is encrypted. See lesson 3's [*Security*](../03-opcua-server/README.md#7-security).

A **virtual input** is an input with no wire: you switch it over the camera's API. **Live stream accessed** is on while something watches the camera's video: if something does, its alarm is raised at once. **Camera tampering** happens when the view is blocked, covered or turned.

## Watch it like a SCADA system

`tools/plant.sh opcua alarms` is the alarm list of a SCADA system, in a terminal. It shows the alarms on the list when it starts, then each alarm event as it arrives:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua alarms
```

In another terminal (load `camera.env` there too), switch virtual input 1 on and off, and acknowledge its alarm, as an operator would:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/virtualinput/activate.cgi?schemaversion=1&port=1"
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/virtualinput/deactivate.cgi?schemaversion=1&port=1"
tools/plant.sh opcua ack 'Virtual input 1'
```

Then cover the camera's lens with your hand, or make its picture dark, for half a minute, and acknowledge that alarm too:

```sh
tools/plant.sh opcua ack 'Camera tampering'
```

On the test camera, an AXIS P1465-LE, the track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) went dark in front of it:

```text
The alarms on the list now:
  (none)
Watching for alarm events; Ctrl+C stops.
13:57:13 UTC  Virtual input 1  severity 500  ACTIVE, not acknowledged  'Virtual input 1 is on'
13:57:16 UTC  Virtual input 1  severity 500  inactive, not acknowledged  'Virtual input 1 is off'
13:57:22 UTC  Virtual input 1  severity 500  inactive, acknowledged  'The alarm was acknowledged'  (off the list)
13:57:46 UTC  Camera tampering  severity 800  ACTIVE, not acknowledged  'Camera tampering happened'
13:57:46 UTC  Camera tampering  severity 800  inactive, not acknowledged  'Camera tampering happened'
13:58:01 UTC  Camera tampering  severity 800  inactive, acknowledged  'The alarm was acknowledged'  (off the list)
```

Each line is one event of an alarm. The virtual input's alarm went active, then inactive, and stayed on the list, not acknowledged, until `plant.sh opcua ack`. Tampering has no state, so its alarm was raised and ended in the same second, and waited on the list. The times are UTC, from the camera's clock. The app logs the same:

```text
ind_uaalarms[1263348]: Virtual input 1 (port 1) is on
ind_uaalarms[1263348]: Virtual input 1 (port 1) is off
ind_uaalarms[1263348]: Virtual input 1: acknowledged
ind_uaalarms[1263348]: Camera tampering (channel 1) happened: alarm
ind_uaalarms[1263348]: Camera tampering: acknowledged
```

`plant.sh opcua ack` acknowledges an alarm's latest event, with the comment "Acknowledged from plant.sh". A second `ack` of the same alarm is refused: it's off the list. Tampering needs the camera's tampering detection, as in lesson 6.

A real SCADA system does the same: it subscribes to the server's events, asks for the list with ConditionRefresh when it connects, and calls Acknowledge when the operator clicks.

## Choose your own events

Open the app's settings page: in the camera's web page, go to **Apps**, and click **Open** on **Industrial 7 OPC UA alarms**. Or go straight to `http://<camera address>/local/ind_uaalarms/index.html`.

![The settings page. Under Choose an event: the event Device / Input ports / Virtual input, its port number 2, the name Virtual input 2, the severity High (800), a note that the event has a state, and an Add button. Under The chosen events: a table of Virtual input 1, Medium (500), Live stream accessed, Low (200), and Camera tampering, High (800), with what kind each is and Up, Down and Remove buttons, and a Save button. Below, the app's latest log lines.](images/page.webp)

It is lesson 6's page, with a severity for each event. The list is the camera's own events. Saving restarts the OPC UA server with the new alarms, so clients reconnect, as a SCADA system does by itself.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17, with [`app/html/index.html`](app/html/index.html) as its settings page. The events part is lesson 6's: the same setting, with a fifth field, the severity, and the same subscriptions. The server is lesson 3's. What's new is the alarms.

### 1. The source of the alarms

An alarm belongs to a **source**: here the Camera object. `add_camera()` makes it an **event notifier**, so clients may subscribe to its events, and links it from the Server object with a `HasNotifier` reference, so a client that subscribes to the whole server gets them too:

```cpp
attributes.eventNotifier = UA_EVENTNOTIFIER_SUBSCRIBE_TO_EVENT;
...
UA_Server_addReference(app.server, UA_NODEID_NUMERIC(0, UA_NS0ID_SERVER),
                       UA_NODEID_NUMERIC(0, UA_NS0ID_HASNOTIFIER), UA_EXPANDEDNODEID_STRING(app.ns, text("Camera")), true);
```

### 2. One alarm per event

`add_alarm()` creates an alarm of the standard type **OffNormalAlarmType**: an alarm for something that should be normal, and isn't. It sets its severity, and enables it (a new alarm is disabled, and a disabled alarm sends nothing):

```cpp
UA_StatusCode status = UA_Server_createCondition(app.server, UA_NODEID_STRING(app.ns, text(id.c_str())),
                                                 UA_NODEID_NUMERIC(0, UA_NS0ID_OFFNORMALALARMTYPE),
                                                 UA_QUALIFIEDNAME(app.ns, text(alarm.name.c_str())), app.camera,
                                                 UA_NODEID_NUMERIC(0, UA_NS0ID_HASCOMPONENT), &alarm.condition);
...
set_field(alarm, "Severity", &alarm.severity, &UA_TYPES[UA_TYPES_UINT16]);
set_state(alarm, "EnabledState", true);
```

An alarm's fields are child nodes, found by name: `set_field()` writes one, such as `Message` or `Retain`, and `set_state()` writes a state's `Id`, true or false.

### 3. Raising and ending

`on_event()` is lesson 6's, but where lesson 6 counted, it calls `raise_alarm()` or `end_alarm()`:

- **Raising** sets the message, puts the alarm on the list (`Retain` true), marks it not acknowledged, and sets `ActiveState` true. open62541 sends the event for that change by itself.
- **Ending** sets `ActiveState` false and the message. The alarm stays on the list unless it has been acknowledged already. open62541 sends no event for this change, so the app calls `UA_Server_triggerConditionEvent()`.

Each event needs its time. The server leaves `Time` and `ReceiveTime` at 0 unless the app sets them, so `stamp()` writes both when an alarm is raised, ended or acknowledged. `set_state()` also writes a full value with a time stamp, not just true or false. Without them, the events said they happened in the year 1601, the start of OPC UA's calendar.

Unlike lesson 6, an event that is already on when the app subscribes raises its alarm: the alarm is the state, not a change, and an operator should see it.

### 4. Acknowledging

An operator acknowledges an alarm by calling its method **Acknowledge**, with the **EventId** of the event they saw, and a comment. open62541 does the work: it checks the EventId, sets `AckedState`, and sends an event. The app asks to be told, with `UA_Server_setConditionTwoStateVariableCallback()`, and takes the alarm off the list if it has ended already:

```cpp
alarm.acked = true;
if (!alarm.active) {
    UA_Boolean retain = false;
    set_field(alarm, "Retain", &retain, &UA_TYPES[UA_TYPES_BOOLEAN]);
}
```

Every event of an alarm has a new EventId. An Acknowledge with an old one fails with `BadEventIdUnknown`: the operator acknowledges what they saw last, not something that has changed since.

### 5. One thread

As in lesson 3, the server runs on the main loop, `UA_Server_run_iterate()` every 50 ms, and the camera's events arrive on the same loop. So `on_event()` changes the alarms directly, with no locks. The one exception is lesson 6's `unsubscribe()`: on AXIS OS 11.11 it ends an old subscription in a short thread, which doesn't touch the alarms.

### Why the build is bigger

The alarm types, such as OffNormalAlarmType, are part of OPC UA's standard address space. open62541 builds a small part of it by default, enough for lesson 3. Alarms need all of it (`UA_NAMESPACE_ZERO=FULL`), built from the OPC Foundation's node set, which the [Dockerfile](Dockerfile) downloads and checks. That makes the first build about two minutes longer, and the package about 1.3 MB instead of lesson 3's 0.5 MB. The app's start-up is no slower, on the test cameras under a second.

### How we tested it

The tests play the operator, with the asyncua library: they subscribe to the alarm events, switch virtual inputs over the camera's API, and acknowledge. They check the alarms' type, severity and names, raising and ending with their messages and times, acknowledging an ended alarm and an active one, that the same event can't be acknowledged twice, ConditionRefresh, any source, an event that is on at the start, a bad setting, and, on the AXIS P1465-LE with the track's control panel in front of it, tampering: the panel goes dark, and the alarm is raised and ended at once, and waits to be acknowledged.

Testing changed the app twice. Its events had no time (the year 1601), until `set_state()` wrote one. And asyncua's own event filter for OffNormalAlarmType asks for fields open62541 doesn't have, which fails with `BadEventFilterInvalid`; `plant.sh opcua alarms` and the tests ask for the fields they show.

## Try it yourself

1. **Confirm.** Some plants want a second step after Acknowledge: **Confirm**, when the cause has been fixed. Look up `ConfirmedState` in open62541's `UA_ENABLE_SUBSCRIPTIONS_ALARMS_CONDITIONS` examples, and keep the alarm on the list until it is confirmed.
2. **Severity from the camera.** Make tampering at night more serious than in the day: raise its severity to 900 while the camera is in night mode (the event **Day night vision**).
3. **A comment.** `plant.sh opcua ack` sends the comment "Acknowledged from plant.sh". Log the comment the operator wrote: it's the alarm's `Comment` field after the acknowledgement.
4. **Shelving.** Look up `ShelvedStateMachine` in the OPC UA specification: how an operator silences an alarm for an hour while someone works on the camera. Which parts would the app need?

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) shows how. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how an alarm in lessons/07-opcua-alarms/app/main.cpp goes from raised to off the list: which functions run, which fields they change, and which of them send an event.
```

**Change it.** This is exercise 2 from *Try it yourself*. In **Agent** mode:

```text
In lessons/07-opcua-alarms, subscribe to the camera's Day night vision event, and while the camera is in night mode raise the severity of the alarm named Camera tampering to 900, and put it back after. Log each change. Build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The severity is put back to the setting's value, not to 500.
- An alarm whose name isn't Camera tampering doesn't change.
- Changing the severity of an alarm on the list sends an event (open62541 does that by itself): `plant.sh opcua alarms` shows it.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot read open62541's own code to see how a severity change sends its event, and gave that event a time, as `set_state()` does. On our camera, forcing night mode (the IR-cut filter off) logged `Camera tampering: severity changed to 900 (night)`, and back on auto, `severity changed to 800 (day)`.

## If something goes wrong

<details>
<summary><code>Could not start the OPC UA server on port 4840</code></summary>

Lesson 3, 4 or 5's app, or something else on the device, already uses the port. Stop it, or set `Port` to another number. The app keeps running and starts the server on the new port at once.

</details>

<details>
<summary>The SCADA system shows no alarms</summary>

Check it subscribes to **events**, not only values, from the Server object or the Camera object. Many clients need alarms turned on per server or per area. Then check with `plant.sh opcua alarms`, which shows what the camera sends.

</details>

<details>
<summary><code>BadEventFilterInvalid</code></summary>

The client asked for fields the server doesn't have. Ask for fewer: the fields of BaseEventType and ConditionType, such as `Message`, `Severity`, `Retain`, `ActiveState/Id` and `AckedState/Id`, are enough for an alarm list.

</details>

<details>
<summary><code>BadEventIdUnknown</code> when acknowledging</summary>

The alarm has changed since the client saw it: each event has a new EventId. Acknowledge the alarm's latest event. `plant.sh opcua ack` does that.

</details>

## Axis's examples

Axis's own example code for the parts, to compare with:

- [`opc-ua-vmd-events-acap`](https://github.com/AxisCommunications/opc-ua-vmd-events-acap): the alarm states of Axis's analytics apps as OPC UA values, which a client reads or watches.
- [`opc-ua-plugin-server`](https://github.com/AxisCommunications/opc-ua-plugin-server): an OPC UA server with plugins; its `ioports` plugin sends a plain OPC UA event for each change of an I/O port, with a time, severity and message. This lesson goes one step further: alarms that stay on a list until acknowledged.
- [`axevent`](https://github.com/AxisCommunications/acap-native-sdk-examples/tree/main/axevent): subscribing to the camera's events.

## Next

This is the last lesson of the track so far. The camera now speaks both of a plant's languages: Modbus to a PLC, and OPC UA to a SCADA system, with values, readings from its picture, and alarms.
