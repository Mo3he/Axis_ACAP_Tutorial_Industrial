---
title: An OPC UA server
summary: Make your Axis device an OPC UA server, with the open62541 library. A SCADA system browses its temperature, load, inputs and limit by name, subscribes to changes, and writes the limit back.
time: 1 to 2 hours
needs: Lesson 1
code: yes
---

# Lesson 3: An OPC UA server

## What you'll learn

- What **OPC UA** is: an address space of named, typed nodes, that a client browses, reads, subscribes to and writes
- How to add an open-source **library** that the SDK doesn't have, open62541, by building it in the Dockerfile, and how to ship its license
- How to run a server on the app's **main loop**, without threads
- How a client's **write** is checked, refused with a status code, or saved as a setting
- Why an open OPC UA server, like Modbus, is only for a trusted network

## The idea

Modbus, in lessons 1 and 2, is numbers at addresses: what register 0 means is in a table on paper. **OPC UA** is the newer standard that plants, machines and MES systems (manufacturing execution systems) use, and it carries the meaning with the data. A server has an **address space**: a tree of **nodes**, each with a name, a type, a description and a timestamp. A client connects, browses the tree, and finds what it needs by name.

| | Modbus (lessons 1 and 2) | OPC UA (this lesson) |
| --- | --- | --- |
| Data | Numbers at addresses | Named nodes, in a tree |
| Types | 16-bit registers, bits | Double, Int32, Boolean, strings, structures, ... |
| Finding things | The register map, on paper | Browse the server |
| Changes | The client asks, again and again | The client subscribes; the server sends changes |
| Security | None | Optional: certificates, encryption, users |
| Port | 502 | 4840 |

This app's address space, under the standard **Objects** folder:

```text
Objects
└── Camera
    ├── Temperature   Double    the chip temperature, °C
    ├── CpuLoad       Double    the 1-minute average
    ├── Uptime        UInt32    seconds
    ├── TooHotAbove   Int32     the temperature limit, °C: writable, the app's setting
    ├── TooHot        Boolean   the temperature is above TooHotAbove
    └── Input1, ...   Boolean   the camera's digital inputs
```

The OPC UA standard is large: sessions, security, browsing, subscriptions, types, alarms, spread over many parts. Writing it yourself, as lesson 1 did with Modbus, would take months. So this app uses **open62541**, an open-source OPC UA library in C, under the Mozilla Public License 2.0. The SDK doesn't include it, so the lesson's Dockerfile builds it.

Large standard, but not a heavy library. open62541 is written to be small and to run on devices with little computing power; its [documentation](https://open62541.org/doc/1.5/) says a server can be well under 100 KB, depending on its address space. It's also a safe choice for real plants: it's widely used in industrial automation, an example server built with it [was certified by the OPC Foundation](https://open62541.org/certification/) for the *Standard Server 2017* profile, and Axis's own OPC UA apps use it too (see [*Axis's examples*](#axiss-examples)).

On an Axis device, you won't notice it: the whole package is under 0.5 MB.

![1, an OPC UA client, such as plant.sh opcua or UaExpert on your computer, connects to the camera's port 4840, browses the address space, reads, subscribes and writes. 2, inside the camera, the open62541 server holds the Camera object and its variables, and runs on the app's main loop, which gives it a turn every 50 ms and writes new readings every second. 3, a write to TooHotAbove is saved as the app's setting, and a change of the settings is applied. 4, the camera's digital input events become the Input variables.](images/how-it-works.webp)

## Build, install and run

Load your camera settings in the terminal, as in lesson 1:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

The first build takes a minute or two longer than usual, because it downloads and builds open62541 first. Later builds reuse it.

<!-- tabs:install -->
### cam.sh

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/03-opcua-server
./build.sh
cam.sh install build/Industrial_3_OPC_UA_server_1_0_0_aarch64.eap
cam.sh start ind_opcua
cam.sh follow ind_opcua
```

### curl

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/03-opcua-server
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_3_OPC_UA_server_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_opcua"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_opcua
```
<!-- /tabs -->

## Browse it like a SCADA system

`tools/plant.sh` has an OPC UA client too. In a second terminal (load `camera.env` there too), browse the device:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua browse
```

It walks the tree from **Objects** and lists every variable, with its type, its value, and its **node ID**, the address a client uses for it:

```text
Camera/Temperature     Double        52.00  ns=2;s=Temperature
Camera/CpuLoad         Double         1.19  ns=2;s=CpuLoad
Camera/Uptime          UInt32       162032  ns=2;s=Uptime
Camera/TooHot          Boolean       False  ns=2;s=TooHot
Camera/TooHotAbove     Int32            70  writable ns=2;s=TooHotAbove
Camera/Input1          Boolean       False  ns=2;s=Input1
```

`ns=2` is the app's **namespace**, `s=` means the ID is a string. The client didn't know any of this before it asked: that's the difference from Modbus.

Now watch it, as a SCADA screen would. The client **subscribes**, and the server sends each change, with the time it happened:

```sh
tools/plant.sh opcua watch
```

In a third terminal (load `camera.env` there too), set the limit below the temperature, and back:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh opcua write TooHotAbove 40
tools/plant.sh opcua write TooHotAbove 70
```

The watch shows the limit change, and a second later, at the next reading, `TooHot`:

```text
Watching 6 variables; Ctrl+C stops.
07:15:35 UTC  Camera/Temperature = 53.00
07:15:35 UTC  Camera/CpuLoad = 1.08
07:15:35 UTC  Camera/Uptime = 162053
07:15:35 UTC  Camera/TooHot = False
07:15:35 UTC  Camera/TooHotAbove = 70
07:15:07 UTC  Camera/Input1 = False
07:15:36 UTC  Camera/Temperature = 52.00
07:15:36 UTC  Camera/Uptime = 162054
...
07:15:40 UTC  Camera/TooHotAbove = 40
07:15:41 UTC  Camera/TooHot = True
07:15:41 UTC  Camera/Uptime = 162059
```

Only what changed is sent: the temperature only when it changes, `Input1` not at all, so its time is still when the app started. The times are in UTC, because the container has no time zone.

Then try what a server should refuse:

```sh
tools/plant.sh opcua write TooHotAbove 200
tools/plant.sh opcua write Temperature 3
```

The client prints the server's answers:

```text
The camera said no: BadOutOfRange, The value was out of range.(BadOutOfRange)
The camera said no: BadNotWritable, The access level does not allow writing to the Node.(BadNotWritable)
```

Any OPC UA client works the same way, such as [UaExpert](https://www.unified-automation.com/products/development-tools/uaexpert.html), free from Unified Automation, or the OPC UA nodes in Node-RED. Connect to `opc.tcp://<camera address>:4840`, with security **None** and an **anonymous** user.

## What you should see

The app logs this:

```text
ind_opcua[528332]: open62541: AccessControl: Unconfigured AccessControl. Users have all permissions.
ind_opcua[528332]: open62541: x509 Certificate Authentication configured, but no encrypting SecurityPolicy. This can leak credentials on the network.
ind_opcua[528332]: OPC UA server at opc.tcp://<camera>:4840, namespace https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial
ind_opcua[528332]: Too hot above 70 °C
ind_opcua[528332]: TooHotAbove set to 40 °C by an OPC UA client
ind_opcua[528332]: TooHotAbove set to 70 °C by an OPC UA client
```

The two warnings come from open62541, and they're true: anyone who can reach the port may read and write, and nothing is encrypted. See [*Security*](#7-security), below.

As in lesson 1, the limit shows on the app's settings page, and a change there shows in the client. Change `Port` there, and the server moves to the new port without a restart.

Devices without a chip temperature sensor read 0 °C. Devices without digital inputs have no `Input` variables.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17, like lessons 1 and 2.

### 1. A library from source

The SDK has GLib, curl, OpenSSL and a few more, but not OPC UA. The [`Dockerfile`](Dockerfile) builds open62541 before the app, in the same container, with the SDK's compiler:

```dockerfile
RUN curl -fsSL -o open62541.tar.gz "https://github.com/open62541/open62541/archive/refs/tags/v$OPEN62541_VERSION.tar.gz" && \
    echo "$OPEN62541_SHA256  open62541.tar.gz" | sha256sum -c - && \
```

The version is fixed, and the download is checked against its **checksum**, so the build is the same every time, and a changed file stops it.

**CMake**, a tool that generates a project's build and runs it, builds a **static** library, `libopen62541.a`, into the SDK's **sysroot**. That is the folder tree inside the container where the SDK keeps the headers and libraries it builds against; the Dockerfile installs into `$SDKTARGETSYSROOT/usr`. The [`Makefile`](app/Makefile) asks `pkg-config --static` for its flags (**pkg-config** is a tool that prints the compiler and linker options a library needs), and the library becomes part of the app's program: there's no extra file to install on the device.

Linking someone's code into your app means shipping their license. The device shows the package's `LICENSE` file under **Apps**, so the Dockerfile appends open62541's license, and the notices of the small libraries it bundles, after the app's own, with the address of its source.

**Static or dynamic?** This app links open62541 **statically**: the library's code is copied into the app's program. The other way is **dynamic** linking: the library stays a separate file (a `.so`) in the package, and the program loads it when it starts. For some licenses, that difference decides how much you must hand over:

| License | Static linking | Dynamic linking |
| --- | --- | --- |
| LGPL, such as libmodbus | People must be able to relink your app with their own copy of the library, so you also ship your app's object files, or its source | People can swap the `.so` file; you ship the library's license and source, not yours |
| MPL 2.0, such as open62541 | Its license, where its source is, and any changes you made to open62541's own files | The same: the MPL works file by file, so how you link doesn't matter |
| MIT, BSD, Apache 2.0 | Their license and notices | The same |

So for open62541, static linking costs nothing and keeps the package to one program. For an LGPL library, dynamic linking is usually the easier choice. This is a guide, not legal advice: read the license of every library you use.

### 2. The server on the main loop

A server usually waits for connections in a loop of its own. open62541 can also take one short **turn** at a time: accept a connection, answer what's waiting, and return. The app gives it a turn every 50 ms from a GLib timer, so the server runs on the main loop, beside the settings and events, with no threads and no locks:

```cpp
static gboolean on_iterate(gpointer user_data) {
    App& app = *static_cast<App*>(user_data);
    if (app.server) {
        UA_Server_run_iterate(app.server, false);
    }
    return G_SOURCE_CONTINUE;
}
```

`false` means "don't wait": the turn returns at once if there's nothing to do. Lesson 1 needed a thread per client and a mutex, because its clients block while they read. Here nothing blocks, so it's simpler. The cost is up to 50 ms before an answer, which is fine for a SCADA system that asks every second.

`start_server()` creates the server with `UA_ServerConfig_setMinimal()`, a basic configuration on the given port, and adds the nodes. A new `Port` stops the server and starts a new one.

### 3. Adding nodes

The **Camera** object goes in the standard Objects folder, and each variable under it. `add_variable()` fills in the attributes a client sees when it browses:

```cpp
attributes.displayName = UA_LOCALIZEDTEXT(text("en-US"), text(name.c_str()));
attributes.description = UA_LOCALIZEDTEXT(text("en-US"), text(description));
attributes.dataType    = type->typeId;
```

Every node has a **node ID**: the namespace, from `UA_Server_addNamespace()`, and here a string, the variable's name. Once a second, `on_tick()` reads the temperature, load and uptime, as in lesson 1, and writes them with `UA_Server_writeValue()`. The server compares, stamps the time, and tells each subscribed client what changed.

open62541's C helpers take `char*`, though they don't change the text, so `text()` turns a `const char*` into one. It's a common sight when C++ calls a C library.

### 4. Saying no, with a reason

`TooHotAbove` doesn't hold a value of its own. It has two **callbacks** instead: a read returns the app's limit, and a write is checked first:

```cpp
if (!value->hasValue || !UA_Variant_hasScalarType(&value->value, &UA_TYPES[UA_TYPES_INT32])) {
    return UA_STATUSCODE_BADTYPEMISMATCH;
}
UA_Int32 degrees = *static_cast<UA_Int32*>(value->value.data);
if (degrees < 0 || degrees > 150) {
    return UA_STATUSCODE_BADOUTOFRANGE;  // the client sees why
}
```

A **status code** goes back to the client, which shows it: `BadOutOfRange`, as you saw. It does the same job as a Modbus exception, with a name instead of a number. A good value is saved as the setting with `ax_parameter_set()`, directly, because the server runs on the main loop. In lesson 1, the client threads had to hand that over with `g_idle_add()`.

The other variables have no write bit in their **access level**, so the server itself refuses them, with `BadNotWritable`. `TooHotAbove` also has the timestamp-write bit, because some clients, such as Python's asyncua, send the time with every write, and the server refuses that without the bit.

### 5. The inputs, from events

An Axis device reports its digital inputs as events, as in Inputs and outputs [lesson 1](https://axis.mohome.net/Axis_ACAP_Tutorial_IO/01-read-input/). `subscribe_inputs()` subscribes to them. The first event from an input adds its variable, so the tree has as many inputs as the device; later events change its value. The event counts ports from 0, and people from 1, so port 0 is `Input1`.

### 6. The library's log

open62541 writes its own log lines, through a **logger** the app gives it. `log_to_syslog()` sends warnings and errors to the app's log, and leaves out the rest: at the info level, the library logs every connection and more. It formats each line with open62541's own formatter, `UA_String_vformat()`, because the library's messages use codes that `printf` doesn't know, such as `%N` for a node ID.

### 7. Security

OPC UA can sign and encrypt everything, with certificates, and ask for a user and a password. This server does neither: it's `setMinimal()`, the same as Modbus, and the warnings in the log say so. On a network you trust, such as a separate machine network behind a firewall, that's how many plants run. On any other network, anyone who reaches port 4840 can read the values and change the limit.

A secure server needs open62541 built with encryption, a certificate for the device, the plant's certificates as trusted, and users. That's a lesson of its own.

## Try it yourself

1. **Units.** OPC UA can say "this is in degrees Celsius" in a standard way, with an **EngineeringUnits** property. Until then, the description says it. Add free memory in MB, read from `/proc/meminfo` (MemAvailable), as a new variable, and say its unit in the description.
2. **A second object.** Add an object **Settings** under Camera, and move `TooHotAbove` into it. What changes in `plant.sh opcua browse`? Does `plant.sh opcua write TooHotAbove 65` still work, and why?
3. **Slower turns.** Change the 50 ms in `g_timeout_add(50, on_iterate, ...)` to 2000. What happens to `browse`? Why doesn't the watch stop?
4. **Two clients.** Run `plant.sh opcua watch` in two terminals, and write the limit from a third. Both watches show the change. Lesson 1 had `MAX_CLIENTS`: what limits clients here?

## Build it yourself

Would you rather write the code than read it? The `exercise` folder is this lesson's app with the important pieces taken out, and a `TODO` comment where each one was. Fill them in, with *How the code works* above as your guide, then build and install it as before:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/03-opcua-server/exercise
./build.sh
```

<!-- exercise-steps -->

1. `app/main.cpp`: Add the variable with UA_Server_addVariableNode(): its node id node(app, name), its parent node(app, "Camera"), the reference HasComponent, the browse name UA_QUALIFIEDNAME(app.ns, ...) of name, the type BaseDataVariableType, and attributes.

   <details><summary>Hint</summary>

   Most of these come from UA_NODEID_NUMERIC(0, UA_NS0ID_...), the standard nodes in namespace 0. The last two arguments can be nullptr: no type definition context and no new node id back.

   </details>

2. `app/main.cpp`: Put value in a UA_Variant with UA_Variant_setScalar() and write it to the variable node(app, name) with UA_Server_writeValue(), which copies it.

   <details><summary>Hint</summary>

   UA_Variant_setScalar() wraps value without copying it, so it doesn't free it either. value is const: cast that away with const_cast, as UA_Variant_setScalar() wants a void*.

   </details>

3. `app/main.cpp`: Refuse a write that isn't one Int32 with UA_STATUSCODE_BADTYPEMISMATCH: check value->hasValue and UA_Variant_hasScalarType().

   <details><summary>Hint</summary>

   UA_Variant_hasScalarType() takes the variant (value->value) and a type from UA_TYPES. Without hasValue there is nothing to check.

   </details>

4. `app/main.cpp`: Refuse a limit below 0 or above 150 °C with UA_STATUSCODE_BADOUTOFRANGE: the client sees why.

   <details><summary>Hint</summary>

   degrees already holds the number the client wrote. Return before anything changes, so a refused write leaves the limit as it was.

   </details>

5. `app/main.cpp`: Give the server its turn with UA_Server_run_iterate(), without waiting (false): it accepts connections and answers requests.

   <details><summary>Hint</summary>

   It handles what is waiting and returns at once; the main loop calls on_iterate() again every 50 ms.

   </details>

6. `app/main.cpp`: Write the four readings into their variables with set_value(), each with its type: UA_TYPES_DOUBLE, UA_TYPES_DOUBLE, UA_TYPES_UINT32 and UA_TYPES_BOOLEAN.

   <details><summary>Hint</summary>

   set_value() takes the app, the variable's name, a pointer into UA_TYPES and a pointer to the value.

   </details>

<!-- /exercise-steps -->

With the TODOs open, the exercise builds, with warnings such as `unused variable 'load'` that point at them. The app starts and logs its address, but `plant.sh opcua browse` can't connect: until TODO 5, the server never gets a turn to answer. Stuck? Open a step's hint above, or run `./check.sh` in the `exercise` folder: it shows only the lines where your files differ from the lesson's. The finished code is in [`app/`](app/).

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories and shows how to review what it does. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/03-opcua-server/app/main.cpp runs the open62541 server without threads, and what happens when a client writes TooHotAbove.
```

**Change it.** This is exercise 1 from *Try it yourself*. In **Agent** mode:

```text
In lessons/03-opcua-server, add a variable FreeMemory (Double, MB) under Camera, read from MemAvailable in /proc/meminfo once a second in on_tick(). Build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- `FreeMemory` is added in `add_nodes()`, so it comes back when the port changes.
- It's read in `on_tick()`, with `set_value()`, like the others, not in a callback of its own.
- `tools/plant.sh opcua browse` lists it, and `write FreeMemory 1` is refused with `BadNotWritable`.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot's change was small and correct: `plant.sh opcua browse` showed `Camera/FreeMemory  Double  408.48`, and writing it was refused with `BadNotWritable`.

## If something goes wrong

<details>
<summary><code>Could not connect to opc.tcp://... Is the app running, and is the port right?</code></summary>

Check that the app runs (`cam.sh list` shows it as running) and that its log says `OPC UA server at opc.tcp://<camera>:4840`. If you changed `Port`, give `plant.sh` the new one: `tools/plant.sh opcua browse 4841`.

</details>

<details>
<summary><code>Could not start the OPC UA server on port 4840: BadInternalError</code></summary>

open62541 says why a few lines before: `Error binding the socket ... (Address already in use)` means something else on the device, such as Axis's own OPC UA server, already uses the port. The app keeps running without a server: stop the other one, or set `Port` to another number, from 1024 up, and it starts at once.

</details>

<details>
<summary>A client can't connect, or asks for a certificate</summary>

Choose the endpoint with security **None**, and log in as **anonymous**. Some clients offer only secure endpoints at first; this server has only the unsecured one.

</details>

<details>
<summary><code>BadTypeMismatch</code> when writing TooHotAbove</summary>

The client sent a different type, such as a Double or a string. Write an Int32, a whole number. Most clients pick the type from the node; some need it set by hand.

</details>

<details>
<summary>There are no Input variables</summary>

The device has no digital inputs, or they haven't reported yet. They appear when the device sends the input's first event, which it does at start for each input.

</details>

## Axis's examples

Axis's own example code for the same thing, to compare with:

- [`opc-ua-server-acap`](https://github.com/AxisCommunications/opc-ua-server-acap): an OPC UA server with open62541, that serves the temperature and the I/O ports, read over D-Bus.
- [`opc-ua-plugin-server`](https://github.com/AxisCommunications/opc-ua-plugin-server): a framework for OPC UA server apps, with plugins for the I/O ports, virtual inputs, thermal cameras and OPC UA events.

## Next

Your Axis device serves its own state over OPC UA. In [lesson 4](../04-stack-light/README.md) it serves what it *sees*: a machine's stack light, read from the video with OpenCV, with a status that says how sure it is.
