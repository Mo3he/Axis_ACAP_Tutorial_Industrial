---
title: An OPC UA client
summary: The camera connects to an OPC UA server, subscribes to named nodes, shows their values as text on the video, and never shows a value the server says is bad.
time: 60 to 90 minutes
needs: Lessons 3 and 8
code: yes
---

# Lesson 9: An OPC UA client

## What you'll learn

- How an **OPC UA client** connects to a server and **subscribes** to named **nodes**, so the server sends each change and the client doesn't have to ask
- What a **status code** is, and why a node with a `Bad` status must not show as a number
- How to **connect again** when the server goes away and comes back
- How to hand what the client thread hears to the main loop, and put it on the video as in lesson 8

## The idea

In lesson 3 the camera was an OPC UA server. Plants have many more servers than clients: a PLC, a gateway or a SCADA system often serves values with names, such as `ns=2;s=Tank/Level`. Now the camera is the client. It connects, says which nodes it wants, and the server sends a message each time one changes. That is a **subscription**. Asking again and again (polling, as in lesson 2) wastes traffic and can miss a short change between two questions.

Every value comes with a **status code**: `Good`, `Uncertain` or `Bad`. A sensor that has failed can still have a last value. If the app showed that number, an operator would trust a number nobody measures. This app shows only a `Good` number. Anything else shows as `--`, and the log says why.

The app does four things:

1. It connects to `Endpoint` and subscribes to the nodes in `Nodes`, at most five, at most every `PublishMs`.
2. It shows the values as one line of text on the video, with the camera's dynamic text, as lesson 8 does: `Level 57  Temp 28.4  Count 146`.
3. It switches the camera event **Value high** on while the first node's value is above `HighAbove`, as lesson 2 does. When there is no good value, because the node is Bad or the server is gone, the event is off.
4. When the server goes away it shows `OfflineText`, and connects again when the server is back.

The security mode is **None** in this lesson, and the app only reads: it never writes to the server. The client doesn't listen on a port, so it doesn't conflict with the OPC UA servers of lessons 3 to 5.

You don't need a PLC: `tools/plant.sh opcua-plc` runs a simulated OPC UA server. It has the tank program of lesson 2's simulated PLC: the level goes up and down between 20 and 90 % about every two minutes. Its nodes are in namespace 2, with string node IDs:

| Node ID | Type | Holds |
| --- | --- | --- |
| `ns=2;s=Tank/Level` | Double | The tank's level in %, 0 to 100 |
| `ns=2;s=Tank/Temperature` | Double | The water's temperature in degrees C |
| `ns=2;s=Counter` | UInt32 | A counter that goes up once a second |
| `ns=2;s=Tank/Pressure` | Double | A pressure sensor that has failed: its status is `BadSensorFailure` |

![1, the app's client thread connects to the OPC UA server, such as the simulated one from plant.sh opcua-plc, and subscribes to the nodes in the Nodes setting. 2, the server sends a message each time a node changes, with the value and a status code. 3, the thread shows only Good values: a Bad node shows two dashes. It makes one line of text and sends it to the camera's dynamic text through the camera's own VAPIX API, so it appears on the video. 4, it hands the first node's value to the main loop, which sends the camera event Value high when the value is above HighAbove.](images/how-it-works.webp)

### The Nodes setting

`Nodes` lists what to watch. Each entry is a label, `=`, and the node's ID. Entries are separated by `|`:

```text
Level=ns=2;s=Tank/Level|Temp=ns=2;s=Tank/Temperature|Count=ns=2;s=Counter
```

The separator is `|` and not `;`, because a node ID has a `;` in it. The label is everything up to the first `=`, and it is what the video shows.

## Build, install and run

### Start the OPC UA server

In a terminal, start the simulated server and leave it running. It prints its values every second:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua-plc
```

It prints one line a second:

```text
A simulated OPC UA server at opc.tcp://<this computer>:4840, namespace 2: Tank/Level, Tank/Temperature, Counter, and Tank/Pressure (a failed sensor). Ctrl+C stops.
level  51 %   temperature 25.0 C   count 0
level  52 %   temperature 25.2 C   count 1
level  53 %   temperature 25.4 C   count 2
level  54 %   temperature 25.6 C   count 3
```

It listens on port **4840** of your computer: the container's port is published there (`-p 4840:4840`), so the camera can reach it. Find your computer's address as in [lesson 2](../02-modbus-client/README.md#your-computers-address).

### Make the overlay

The app puts its text in the dynamic text `#D1`. Make a text overlay whose text is `#D1`, as in [lesson 8](../08-plc-overlay/README.md#make-the-overlay). If you did that lesson, the overlay is already there.

### Build, install and start

Load your camera settings, build the lesson, and tell the app where the server is. Then use the tab for your way of working:

<!-- tabs:install -->
### cam.sh

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/09-opcua-client
./build.sh
cam.sh install build/Industrial_9_OPC_UA_client_1_0_0_aarch64.eap
cam.sh set ind_uaclient Endpoint opc.tcp://192.168.2.14:4840
cam.sh start ind_uaclient
cam.sh follow ind_uaclient
```

### curl

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/09-opcua-client
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_9_OPC_UA_client_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" --get --data-urlencode "root.Ind_uaclient.Endpoint=opc.tcp://192.168.2.14:4840" \
  "http://$CAM/axis-cgi/param.cgi?action=update"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_uaclient"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_uaclient
```
<!-- /tabs -->

The settings and their defaults:

| Setting | Default | Meaning |
| --- | --- | --- |
| `Endpoint` | (empty) | The server's address, such as `opc.tcp://192.168.2.14:4840` |
| `Nodes` | the three nodes above | What to watch: `label=nodeid`, separated by `\|`, at most 5 |
| `PublishMs` | 500 | How often the server may send changes, in milliseconds, 100 to 60000 |
| `HighAbove` | 80 | The limit for the first node, in its own units. Value high is on above it |
| `OfflineText` | `OPC UA offline` | The text on the video while the server can't be reached |
| `TextIndex` | 1 | Which dynamic text, 1 to 16 (`#D1` to `#D16`) |
| `Channel` | 1 | The video channel of the overlay |

## What you should see

With the simulated server running, the app logs this:

```text
2026-12-18T17:36:14.740+01:00 [ INFO    ] ind_uaclient[1220069]: OPC UA server opc.tcp://192.168.2.12:4840, 3 node(s), every 500 ms; Value high above 80; text #D1 on channel 1
2026-12-18T17:36:14.827+01:00 [ INFO    ] ind_uaclient[1220069]: Connected to the OPC UA server at opc.tcp://192.168.2.12:4840, subscribed every 500 ms
2026-12-18T17:36:15.265+01:00 [ INFO    ] ind_uaclient[1220069]: Level (ns=2;s=Tank/Level) = 57, Good
2026-12-18T17:36:15.265+01:00 [ INFO    ] ind_uaclient[1220069]: Temp (ns=2;s=Tank/Temperature) = 28.4, Good
2026-12-18T17:36:15.265+01:00 [ INFO    ] ind_uaclient[1220069]: Count (ns=2;s=Counter) = 146, Good
2026-12-18T17:36:15.572+01:00 [ INFO    ] ind_uaclient[1220069]: Overlay text #D1 set (values): Level 57  Temp 28.4  Count 146
2026-12-18T17:36:39.265+01:00 [ INFO    ] ind_uaclient[1220069]: Value high is now ON (81, limit 80)
2026-12-18T17:36:58.264+01:00 [ INFO    ] ind_uaclient[1220069]: Value high is now OFF (80, limit 80)
```

The app logs each node's first value, with its status, and the first overlay text. After that it logs only changes of state: a value is not logged each time it changes, or the log would fill up. The text on the video changes with every value. You can read it back from the camera with the documented `gettext` call:

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/dynamicoverlay.cgi?action=gettext&text_index=1"
```

```text
{"text": "Level 39  Temp 25.5  Count 128"}
```

To use the event, make a rule as in [Foundations lesson 3](https://axis.mohome.net/Axis_ACAP_Tutorials/03-events/), with **Industrial 9 OPC UA client: Value high** as its condition.

## Make it fail on purpose

OPC UA tells you more than a number: it also tells you whether to trust it. Try three things.

**A bad node and a missing node.** Add the failed pressure sensor and a node that doesn't exist:

<!-- tabs:fail -->
### cam.sh

```sh
cam.sh set ind_uaclient Nodes 'Level=ns=2;s=Tank/Level|Pressure=ns=2;s=Tank/Pressure|Ghost=ns=2;s=Tank/Missing'
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" --get \
  --data-urlencode 'root.Ind_uaclient.Nodes=Level=ns=2;s=Tank/Level|Pressure=ns=2;s=Tank/Pressure|Ghost=ns=2;s=Tank/Missing' \
  "http://$CAM/axis-cgi/param.cgi?action=update"
```
<!-- /tabs -->

**The server goes away.** Stop the simulated server with Ctrl+C, wait a few seconds, and start it again. Change a setting while the app runs, such as `HighAbove`, with `cam.sh set ind_uaclient HighAbove 50`.

On our camera, the app logged this:

```text
2026-12-18T17:33:22.466+01:00 [ INFO    ] ind_uaclient[1218795]: OPC UA server opc.tcp://192.168.2.12:4840, 3 node(s), every 500 ms; Value high above 80; text #D1 on channel 1
2026-12-18T17:33:22.647+01:00 [ INFO    ] ind_uaclient[1218795]: Connected to the OPC UA server at opc.tcp://192.168.2.12:4840, subscribed every 500 ms
2026-12-18T17:33:22.655+01:00 [ WARNING ] ind_uaclient[1218795]: Can't watch Ghost (ns=2;s=Tank/Missing): BadNodeIdUnknown; trying again every 10 s
2026-12-18T17:33:23.148+01:00 [ INFO    ] ind_uaclient[1218795]: Level (ns=2;s=Tank/Level) = 36, Good
2026-12-18T17:33:23.149+01:00 [ WARNING ] ind_uaclient[1218795]: Pressure (ns=2;s=Tank/Pressure) has status BadSensorFailure: shown as --, not as a number
2026-12-18T17:33:23.178+01:00 [ INFO    ] ind_uaclient[1218795]: Overlay text #D1 set (values): Level 36  Pressure --  Ghost --
2026-12-18T17:33:47.922+01:00 [ WARNING ] ind_uaclient[1218795]: Lost the OPC UA server at opc.tcp://192.168.2.12:4840: the connection was closed; trying again every 5 s
2026-12-18T17:33:47.944+01:00 [ INFO    ] ind_uaclient[1218795]: Overlay text #D1 set (OPC UA offline): OPC UA offline
2026-12-18T17:33:52.980+01:00 [ INFO    ] ind_uaclient[1218795]: Connected to the OPC UA server at opc.tcp://192.168.2.12:4840, subscribed every 500 ms
2026-12-18T17:33:53.482+01:00 [ INFO    ] ind_uaclient[1218795]: Level (ns=2;s=Tank/Level) = 55, Good
2026-12-18T17:33:53.508+01:00 [ INFO    ] ind_uaclient[1218795]: Overlay text #D1 set (values): Level 55  Pressure --  Ghost --
2026-12-18T17:34:13.523+01:00 [ INFO    ] ind_uaclient[1218795]: OPC UA server opc.tcp://192.168.2.12:4840, 3 node(s), every 500 ms; Value high above 50; text #D1 on channel 1
2026-12-18T17:34:13.524+01:00 [ INFO    ] ind_uaclient[1218795]: Value high is now ON (75, limit 50)
2026-12-18T17:34:13.738+01:00 [ INFO    ] ind_uaclient[1218795]: Connected to the OPC UA server at opc.tcp://192.168.2.12:4840, subscribed every 500 ms
2026-12-18T17:34:14.240+01:00 [ INFO    ] ind_uaclient[1218795]: Level (ns=2;s=Tank/Level) = 76, Good
2026-12-18T17:34:14.262+01:00 [ INFO    ] ind_uaclient[1218795]: Overlay text #D1 set (values): Level 76  Pressure --  Ghost --
```

- **`BadNodeIdUnknown`** is the server's answer when the node isn't there. The app watches the node anyway: it tries again every 10 seconds, in case the node appears later, but logs the problem once.
- **`BadSensorFailure`** is the status the simulated server gives the pressure node. The server still sends a value with it, but the app doesn't show it: the text says `Pressure --`.
- When the server is gone, the app shows `OfflineText`, tries again every 5 seconds, and carries on by itself when the server is back. The simulated tank starts again from 50 %.
- A change of a setting makes the app connect again with the new settings at once. It doesn't restart. In the log, the new limit of 50 switched Value high on straight away.

If Value high is on when the server goes away, the app turns it off: there is no good value any more. With `HighAbove` set to 0, our camera logged this when we stopped the server:

```text
2026-12-21T08:05:53.458+01:00 [ INFO    ] ind_uaclient[614193]: Value high is now OFF (no good value)
2026-12-21T08:05:53.473+01:00 [ INFO    ] ind_uaclient[614193]: Overlay text #D1 set (OPC UA offline): OPC UA offline
```

## How the code works

The app is [`app/main.cpp`](app/main.cpp), with the `Nodes` setting and the text formatting in [`app/nodes.h`](app/nodes.h). It has no OPC UA code of its own for the protocol: it uses the open62541 library, which you built into lesson 3's server. The overlay call and the event are lesson 8's and lesson 2's. A host test of `nodes.h` is in [`test/`](test/nodes_test.cpp).

### 1. The library

The `Dockerfile` builds open62541 at a fixed version, checked against its checksum, as in lesson 3. The client is part of the same library, so nothing else is added, and the package's `LICENSE` has the same notices. The client's code in the library triggers one GCC warning when the linker joins everything, so the `Makefile` makes that one warning (`maybe-uninitialized`) not an error. Warnings in the app's own code are still errors.

### 2. A thread of its own

`UA_Client_run_iterate()` waits for the server's messages, so it runs on a thread, as the Modbus polling thread of lesson 2 does. The thread connects, subscribes and listens:

```cpp
UA_StatusCode status = UA_Client_connect(client, config.endpoint.c_str());
```

```cpp
UA_StatusCode result = UA_Client_run_iterate(client, 100);
```

The thread never touches settings or events. What it has to say goes to the main loop with `g_idle_add()`, in a `Message`, as in lessons 2 and 8. The main loop logs each problem once, with one "last message" for each source: the server, the overlay, and each node.

### 3. The subscription

A **subscription** asks the server to check its nodes every `PublishMs` and send the changes. Each node in it is a **monitored item**:

```cpp
UA_CreateSubscriptionRequest request = UA_CreateSubscriptionRequest_default();
request.requestedPublishingInterval  = config.publish_ms;
UA_CreateSubscriptionResponse response =
    UA_Client_Subscriptions_create(client, request, nullptr, nullptr, nullptr);
```

```cpp
UA_MonitoredItemCreateRequest item = UA_MonitoredItemCreateRequest_default(reading.node);
item.requestedParameters.samplingInterval = config.publish_ms;
UA_MonitoredItemCreateResult result = UA_Client_MonitoredItems_createDataChange(
    client, subscription, UA_TIMESTAMPSTORETURN_BOTH, item, &reading, on_data, nullptr);
```

The node ID text from the settings becomes a `UA_NodeId` with `UA_NodeId_parse()`. `on_data` is called, inside `UA_Client_run_iterate()`, each time the server sends a change. The `&reading` is passed back to it, so it knows which node changed. The server's answer to the request can be a refusal: `result.statusCode` is `BadNodeIdUnknown` for a node that isn't there, and the app logs that, once.

### 4. Status codes

This is the heart of the lesson. Each notification is a `UA_DataValue`: a value, a status and times. The app shows a number only when the status is `Good` and the value is a type it can turn into a number:

```cpp
UA_StatusCode status = data->hasStatus ? data->status : UA_STATUSCODE_GOOD;
double number        = 0;
bool good            = false;
if (UA_StatusCode_isGood(status)) {
    if (data->hasValue && to_number(&data->value, number)) {
        good = true;
    } else {
        status = UA_STATUSCODE_BADTYPEMISMATCH;  // Good, but not a number we can show
    }
}
```

A `Bad` status, and an `Uncertain` one too, leaves `good` false. The text then shows `--` for that node. `UA_StatusCode_name()` gives the status code's name for the log. Lesson 4 follows the same rule on the server's side: keep a status honest, and don't guess a number.

### 5. Reconnecting

After each pass of the loop, the thread asks the client how it is:

```cpp
UA_Client_getState(client, &channel, &session_state, &connect_status);
if (session.lost || channel != UA_SECURECHANNELSTATE_OPEN || session_state != UA_SESSIONSTATE_ACTIVATED) {
```

When the connection is gone, the thread deletes the client, shows `OfflineText`, waits 5 seconds and builds a new client and a new subscription. Starting over is simpler than repairing a half-dead session, and it also handles a server that restarted and forgot the subscription.

A server that loses its power, or a cable that is pulled out, closes nothing: the connection just goes quiet. But a healthy server is quiet too when no value changes. So `new_client()` has open62541 ask the server for its state every 10 seconds:

```cpp
client_config.inactivityCallback        = on_no_answer;
client_config.connectivityCheckInterval = CHECK_S * 1000;
```

Without an answer within 5 seconds, `on_no_answer()` marks the connection as lost. The `subscriptionInactivityCallback` covers a server that still answers but sends nothing for the subscription any more.

### 6. The video and the event

`Overlay::set_text()` and `show()` are lesson 8's: the documented `dynamicoverlay.cgi?action=settext` call, with the app's own VAPIX service account, only when the text changed. The text waits until every node has a first answer, a value or a refusal, so it doesn't show `--` for a moment each time the app connects. The event is lesson 2's: `check_high()` on the main loop compares the first node's last good value with `HighAbove`. Unlike lesson 2, it doesn't keep that value when it can't be trusted: when the first node turns Bad or the server is lost, the event goes off and the log says `Value high is now OFF (no good value)`.

A subscription only sends changes, so `show()` alone would not try a failed overlay call again while the values stay the same. The listen loop tries it again every 5 seconds until it works.

When the app stops, or `TextIndex` or `Channel` changes, the thread puts `OfflineText` in the place of the values. Otherwise the last numbers would stay on the video, and nobody could see that they are old.

### 7. Which thread

| Thread | Does |
| --- | --- |
| Main loop | Settings, the log, the camera event |
| Client thread | The connection, the subscription, the overlay call. It may block on the network |

## Try it yourself

1. **Confirm.** Stop the simulated server and start it again. In the log, find where the app shows the offline text, and when it connects again.
2. **A node that is Bad.** Add `Pressure=ns=2;s=Tank/Pressure` to `Nodes`. Check that the video shows `Pressure --`, not `Pressure 0`. Why is `0` the worst answer here?
3. **A text for a Bad node.** Add a setting `BadText`, `--` by default. A node without a good value shows `BadText` instead of `--` in the text.
4. **Subscribe, don't poll.** Set `PublishMs` to 5000. How often does the text change now? Set it to 100. The log line `subscribed every ... ms` shows the interval the server agreed to: a server may change the number you ask for.

> [!WARNING]
> Security mode None sends everything in clear text and accepts any server. Use it only on a network you trust. A real plant uses an encrypted mode and certificates, and the app should only read from servers whose certificate it knows.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories. Try the *Change it* exercise yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/09-opcua-client/app/main.cpp gets a value from the OPC UA server to the video overlay, and why a node with a Bad status doesn't show as a number. Name the functions involved.
```

**Change it.** This is exercise 3 from *Try it yourself*. In **Agent** mode:

```text
In lessons/09-opcua-client, add a setting BadText, with the default --. A node that has no Good value shows BadText instead of -- in the overlay text. Then build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The new setting is read in `apply_settings()`, is in `manifest.json`, and is in the list of settings that register callbacks.
- The text is still made on the client thread, and a `Bad` node still never shows a number.
- Nothing else about the values, the log or the event changed.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
The app logs this:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Claude's change built and worked without a fix from us. With the default, our camera showed `Pressure --` as before. With `BadText` set to `no data`, it showed `Level 61  Pressure no data  Ghost no data`: the failed node and the missing one both use the new text. Claude also put the text in a log line, which now says `shown as no data, not as a number`. The prompt didn't ask for that, but the old line would have been wrong. It didn't add a check for another `BadText` to the host test in `test/`, and it said so.

## If something goes wrong

<details>
<summary><code>Can't reach the OPC UA server at ...: BadConnectionRejected</code></summary>

The log has an open62541 line before it, `Could not open a TCP connection to the Endpoint`. Nothing answers at that address and port: the wrong port answers at once, and a wrong address after a few seconds. Check that `plant.sh opcua-plc` runs, that `Endpoint` has your computer's address on the network, not `localhost` (on the camera, that means the camera itself), and that your firewall lets in port 4840.

</details>

<details>
<summary><code>Can't watch ...: BadNodeIdUnknown</code></summary>

The server has no node with that ID. Check the namespace number (`ns=2`) and the spelling: a string ID is case sensitive. Browse the server with an OPC UA client such as UaExpert to see the IDs.

</details>

<details>
<summary><code>'...' is not a node ID</code></summary>

The text after `=` isn't an OPC UA node ID. Write it like `ns=2;s=Tank/Level`, or `ns=2;i=1234` for a numeric ID.

</details>

<details>
<summary><code>Nodes setting: Skipped '...': write each node as label=nodeid</code></summary>

An entry has no label, or no `=`. Separate entries with `|`, not `;`.

</details>

<details>
<summary>The log says <code>... has status Bad...</code> for a node that works in another client</summary>

Look at the name of the status code. `BadNodeIdUnknown` is a wrong ID. A code such as `BadSensorFailure` comes from the server itself: ask who runs it. This lesson uses no login, so a server that wants one refuses.

</details>

<details>
<summary>The overlay call works, but no text shows</summary>

The camera has no text overlay that contains `#D1` (or `#D<TextIndex>`). See [lesson 8](../08-plc-overlay/README.md#make-the-overlay).

</details>

## Axis's examples

Axis's own example code for the parts, to compare with:

- The VAPIX [Overlay API](https://developer.axis.com/vapix/network-video/overlay-api/): the dynamic text call.
- open62541's [client examples](https://github.com/open62541/open62541/tree/v1.5.11/examples): `client_connect.c` and `tutorial_client_firststeps.c` show a connection and a read, and `client_subscription_loop.c` a subscription like this one.

## Next

The camera reads a PLC over Modbus and over OPC UA, and shows the values on the video. Rockwell PLCs speak neither: in [lesson 10](../10-enip-tags/README.md) your Axis device reads a ControlLogix PLC's tags by name, over EtherNet/IP.
