---
title: A Modbus TCP server
summary: Make your Axis device a Modbus device a PLC can read. It serves its temperature, load and uptime as registers, takes a temperature limit back, and sends an event above it.
time: 45 to 90 minutes
needs: Foundations lessons 0 to 3
code: yes
---

# Lesson 1: A Modbus TCP server

## What you'll learn

- What **Modbus** is: registers, coils, addresses and function codes, and what a request looks like on the wire
- How to write a small **Modbus TCP server** yourself, with GLib's socket service and one thread per client
- How to share data safely between those threads and the main loop
- How a PLC can **change a setting** of your app, and how the device then acts on it with an event

## The idea

Factories, water plants and buildings are run by **PLCs** (programmable logic controllers) and **SCADA** systems (supervisory control and data acquisition: the screens and servers that operators use to watch and control a plant). Most of them speak **Modbus**, a protocol from 1979 that is still everywhere because it's so simple: a device has numbered **registers**, and a client asks for them by number. Modbus TCP is the same over a network, on port 502.

| Modbus has | It holds | A client may |
| --- | --- | --- |
| **Input registers** | 16-bit numbers: measurements | Read them (function 4) |
| **Holding registers** | 16-bit numbers: settings | Read (3) and write them (6, 16) |
| **Discrete inputs** | Single bits: states | Read them (2) |
| **Coils** | Single bits: outputs to switch | Read (1) and write them (5, 15) |

There are no names, types or units on the wire, only numbers at addresses. What each address means is agreed in a **register map**, the table every Modbus device comes with. This app's map:

| Address | Type | Holds |
| --- | --- | --- |
| 0 | Input register | Chip temperature in tenths of a degree: `523` is 52.3 °C |
| 1 | Input register | CPU load, the 1-minute average, in hundredths: `140` is 1.40 |
| 2 and 3 | Input registers | Uptime in seconds, 32 bits: the high 16 bits, then the low 16 |
| 0 | Holding register | `TooHotAbove`, the temperature limit in whole °C |
| 0 | Discrete input | Too hot: the temperature is above the limit |

Above the limit, the app also sends a stateful event, **Too hot**, so rules can act on it like any other event (Foundations lesson 3). A PLC can read the temperature, change the limit, and see the result, all in Modbus.

![1, a PLC, a SCADA system or plant.sh on your computer sends a Modbus request to the camera's port 1502 and gets an answer. 2, inside the camera, the app, ind_modbus, serves each client on its own thread and reads or writes the registers: input registers 0 to 3, holding register 0 and discrete input 0. 3, once a second the app reads the temperature, load and uptime from /sys and /proc into the input registers. 4, a write to holding register 0 is saved as the TooHotAbove setting. 5, above that limit, the Too hot event switches on, for camera rules.](images/how-it-works.webp)

## Build, install and run

This track builds on the [ACAP Foundations](https://axis.mohome.net/Axis_ACAP_Tutorials/): do lessons 0 to 3 there first. They set up Docker or Podman, `camera.env` and `cam.sh`, and teach settings and events.

Open a terminal and load `camera.env`, which holds your camera's address and login, so `cam.sh` works:

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
```

Then get this track's code next to the Foundations, in `~/acap`, and build the lesson:

<!-- tabs:install -->
### cam.sh

```sh
cd ~/acap
git clone https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial.git
cd Axis_ACAP_Tutorial_Industrial/lessons/01-modbus-server
./build.sh
cam.sh install build/Industrial_1_Modbus_server_1_0_0_aarch64.eap
cam.sh start ind_modbus
cam.sh follow ind_modbus
```

### curl

```sh
cd ~/acap
git clone https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial.git
cd Axis_ACAP_Tutorial_Industrial/lessons/01-modbus-server
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_1_Modbus_server_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_modbus"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_modbus
```
<!-- /tabs -->

## Read it like a PLC

You don't need a PLC. `tools/plant.sh` plays one: it runs a Modbus client in a container, with the Docker or Podman you already have, so there's nothing else to install. The first run builds its image, which takes a minute. In a second terminal (load `camera.env` there too):

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh read
```

It reads all the registers once a second, and shows both what's on the wire and what it means:

```text
input registers [370, 57, 1, 15636]  holding [70]  discrete [0]  ->  37.0 °C, load 0.57, up 81172 s, too hot above 70 °C: no
```

Stop it with Ctrl+C. Now be the PLC that changes the limit. Set it a few degrees below the temperature it read, here 30, and the device is too hot:

```sh
tools/plant.sh write 30
tools/plant.sh write 70
```

Any Modbus TCP client works the same way, such as the one in your PLC's programming tool or a free one on your computer. Give it the device's address, port **1502** and unit ID 1. Some tools number registers from 1 instead of 0, or as 30001 and 40001: in those, the app's input register 0 is 1 or 30001.

## What you should see

The app logs this while `plant.sh` reads and writes:

```text
ind_modbus[266827]: Modbus TCP server on port 1502
ind_modbus[266827]: Too hot above 70 °C
ind_modbus[266827]: 192.168.1.1 connected
ind_modbus[266827]: 192.168.1.1 disconnected
ind_modbus[266827]: TooHotAbove set to 30 °C by 192.168.1.1
ind_modbus[266827]: Too hot is now ON (37.0 °C)
ind_modbus[266827]: 192.168.1.1 connected
ind_modbus[266827]: 192.168.1.1 disconnected
ind_modbus[266827]: TooHotAbove set to 70 °C by 192.168.1.1
ind_modbus[266827]: Too hot is now OFF (37.0 °C)
```

The address is your computer's, as the device sees it. The limit also shows on the app's settings page, under **Apps**, because a write from Modbus *is* the setting. To use the event, make a rule as in [Foundations lesson 3](https://axis.mohome.net/Axis_ACAP_Tutorials/03-events/), with **Industrial 1 Modbus server: Too hot** as its condition.

Devices without a chip temperature sensor read 0 °C, so they're never too hot.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in C++17. It uses GLib and the ACAP libraries the same way the C lessons do, and a few C++ tools where they make the code shorter: a small class with a lock, and `std::vector` for the bytes.

### 1. A request on the wire

Every Modbus TCP request is a 7-byte header, the **MBAP header**, then the request itself, the **PDU**. This is `plant.sh` asking for input registers 0 to 3, and the device's answer, as captured from the device:

```text
request  00 01 00 00 00 06 01 04 00 00 00 04
reply    00 01 00 00 00 0b 01 04 08 02 08 00 c3 00 01 cf 35
```

| Bytes | Means |
| --- | --- |
| `00 01` | Transaction ID: the client's number for this request; the answer repeats it |
| `00 00` | Protocol ID: always 0 for Modbus |
| `00 06`, `00 0b` | Length of what follows: 6 bytes in the request, 11 in the answer |
| `01` | Unit ID: which device behind a gateway; an Axis device answers to any |
| `04` | Function 4: read input registers |
| `00 00 00 04` | Start at address 0, read 4 registers |
| `08` | The answer has 8 bytes of data |
| `02 08 00 c3 00 01 cf 35` | 520 (52.0 °C), 195 (load 1.95), then 1 and 53045: uptime 1 × 65536 + 53045 = 118581 s |

All numbers are **big-endian**: the high byte first. The app reads them with `get16()`:

```cpp
static uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] << 8 | p[1]);
}
```

### 2. One thread per client

A PLC connects once and keeps asking, every second or faster, sometimes for hours. GLib's `GThreadedSocketService` gives each connection its own thread, so a slow client never holds up the others:

```cpp
app.service = g_threaded_socket_service_new(MAX_CLIENTS);
g_socket_listener_add_inet_port(G_SOCKET_LISTENER(app.service), port, nullptr, &error);
g_signal_connect(app.service, "run", G_CALLBACK(on_client), &app);
```

`on_client()` runs on that thread: it reads a header and a request, answers, and repeats until the client hangs up. It may block while it waits, because it's not the main loop. After `IDLE_TIMEOUT_S` (60 seconds) of silence, `g_socket_set_timeout()` makes the read fail, and the app hangs up, so a client that went away doesn't keep one of the `MAX_CLIENTS` (4) places forever.

### 3. Sharing the registers

The main loop writes the readings once a second; the client threads read them at the same moment. Without care, a client could read the temperature from one second and the load from the next, or worse. The `Registers` class keeps them behind a **mutex**, a lock that only one thread can hold at a time, so the others wait their turn:

```cpp
Values get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return values_;
}
```

`std::lock_guard` locks the mutex and unlocks it when the function returns, however it returns. `get()` hands back a **copy**, so a client thread answers from one consistent set of values and never holds the lock while it talks to the network.

### 4. Answering, and saying no

`answer()` handles one request. For a read it checks the count and the address range, then packs the values; for a write it checks the value too. Anything it can't do gets a Modbus **exception**: the function code with its top bit set, and a reason:

| Exception | When | Example |
| --- | --- | --- |
| 1, illegal function | The app doesn't support the function | Reading coils (function 1): this app has none |
| 2, illegal data address | The address isn't in the register map | Input register 3 and 4: there are only 0 to 3 |
| 3, illegal data value | The count or the value is wrong | Writing 999 °C to `TooHotAbove` |

```text
request  00 02 00 00 00 06 01 04 00 03 00 02
reply    00 02 00 00 00 03 01 84 02
```

`84` is function 4 with the top bit set, and `02` the reason. A real PLC shows that as a fault on the device, which is much better than an answer with made-up numbers.

### 5. A write becomes a setting

`TooHotAbove` is both holding register 0 and an app setting. When a PLC writes it, the client thread stores the new value in the registers at once, but saving the setting belongs to the main loop, like everything that touches the device's settings (Foundations lesson 2). `g_idle_add()` hands the job over:

```cpp
app.registers.set_too_hot_above(value);
g_idle_add(save_too_hot_above, new std::pair<App*, std::string>(&app, client));
```

Saving the setting calls the app's own change callback, as a change from the web page would, so there's one path for every change, wherever it came from. The value survives a restart, and the web page shows what the PLC set.

### 6. Port 1502, not 502

Modbus TCP's own port is 502. Ports below 1024 are for programs that run as root, and ACAP apps don't, so the app listens on **1502** by default. Most PLCs and SCADA systems let you set the port per device. If yours can't, a small gateway or a port forward in the network does it. Change `Port` in the settings, and the app moves to the new port at once, without a restart: `listen_on()` closes the old listener and opens a new one.

### 7. Why no Modbus library?

There is a well-known C library for Modbus, [libmodbus](https://libmodbus.org/), and Axis's [`modbus-acap`](https://github.com/AxisCommunications/modbus-acap) uses it. This lesson doesn't, for three reasons:

- **You see the protocol.** Modbus TCP is small: a 7-byte header, a function code, an address and a count. Packing and reading those bytes yourself, as `answer()` does, shows exactly what a PLC sends and what it gets back. With a library, all of that is one call, and the bytes stay hidden.
- **Nothing extra to build.** libmodbus isn't part of the ACAP SDK, so the build would first have to download and compile it, as the OPC UA lessons do with open62541.
- **Its license.** libmodbus is under the LGPL, a license for libraries. You may use it in an app, but an app that has it built in must let people swap in their own copy of the library, which needs some care to get right.

OPC UA is a different story. It's a large protocol, with sessions, security, browsing and subscriptions, and nobody writes it by hand, so lessons 3 to 5 and 7 use a library.

A library earns its place for **Modbus RTU** on a serial **RS-485** line (a two-wire cable that many PLCs and sensors use), where the timing between bytes matters and libmodbus already handles it well. A later serial lesson is the natural place to use it.

## Try it yourself

1. **More registers.** Add input register 4: free memory in MB, from `/proc/meminfo`. Update the register map in the comment at the top, and read it with `plant.sh` (it reads 4 registers; change `count`).
2. **A real output.** Add coil 0 that switches the device's output port, with function 5. Inputs and outputs [lesson 2](https://axis.mohome.net/Axis_ACAP_Tutorial_IO/02-drive-output/) shows the VAPIX request.
3. **A float.** Many devices send a temperature as a 32-bit float in two registers. Add input registers 5 and 6 with the temperature as an IEEE 754 float, and decode it on the PLC side. Which order do the two halves go in? (There's no standard: that's why PLC tools have a "swap words" option.)
4. **Five clients.** Start `plant.sh read` in five terminals. What does the fifth one do, and when does it start?

## Build it yourself

Would you rather write the code than read it? The `exercise` folder is this lesson's app with the important pieces taken out, and a `TODO` comment where each one was. Fill them in, with *How the code works* above as your guide, then build and install it as before:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/01-modbus-server/exercise
./build.sh
```

<!-- exercise-steps -->

1. `app/main.cpp`: Fill the four input registers, as in the register map at the top: the temperature in tenths of a degree, the load in hundredths, then the uptime's high 16 bits and its low 16 bits. Round with + 0.5.

   <details><summary>Hint</summary>

   Each register holds 16 bits, so the 32-bit uptime takes two: `>> 16` gives the high half and `& 0xffff` the low one. Cast each value to uint16_t.

   </details>

2. `app/main.cpp`: Return the 16-bit number at p. Modbus is big-endian: p[0] is the high byte, p[1] the low byte.

   <details><summary>Hint</summary>

   Shift the high byte left by 8 and combine it with the low byte using `|`.

   </details>

3. `app/main.cpp`: Append value to out as two bytes, high byte first.

   <details><summary>Hint</summary>

   push_back() adds one byte; `>> 8` gives the high byte and `& 0xff` the low one.

   </details>

4. `app/main.cpp`: Refuse a request that reaches past the last address (start + count more than size) with exception 2, ILLEGAL_ADDRESS.

   <details><summary>Hint</summary>

   start and count come from the request; size is how many registers or inputs this table has. fail() builds the exception reply.

   </details>

5. `app/main.cpp`: Refuse a limit above 150 °C, the setting's range, with exception 3, ILLEGAL_VALUE.

   <details><summary>Hint</summary>

   The limit is in whole degrees in the request. Check it before you store it, so a refused write changes nothing.

   </details>

6. `app/main.cpp`: Start the answer with its 7-byte header: the request's transaction id (header[0] and header[1]), the protocol id 0 (two bytes), the length of what follows (the unit id and the reply) with put16(), and the unit id, header[6].

   <details><summary>Hint</summary>

   The length counts the bytes after it: one for the unit id plus the reply. Put the two zero bytes of the protocol id in when you make the vector, then use put16() for the length and push_back() for the unit id.

   </details>

<!-- /exercise-steps -->

With the TODOs open, the exercise builds, with warnings such as `unused parameter 'p'` that point at them. The app starts, but answers no PLC: until TODO 2, `get16()` reads every length as 0, so the app logs `sent something that isn't Modbus TCP; hanging up`, and `plant.sh read` says the connection ended. Stuck? Open a step's hint above, or run `./check.sh` in the `exercise` folder: it shows only the lines where your files differ from the lesson's. The finished code is in [`app/`](app/).

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories and shows how to review what it does; the prompts work in other AI assistants too. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/01-modbus-server/app/main.cpp reads one Modbus TCP request from the socket, and why the registers are behind a mutex.
```

**Change it.** This is exercise 1 from *Try it yourself*. In **Agent** mode:

```text
In lessons/01-modbus-server, add input register 4: free memory in MB, read from /proc/meminfo (MemAvailable). Update the register map comment and the address check, then build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The address check for function 4 allows 5 registers now, and reading 6 still gets exception 2.
- The memory is read on the main loop, in `on_tick()`, not in the client thread.
- `tools/plant.sh read` still works: it reads only registers 0 to 3.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
plant.sh shows this error:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot's first build failed: it made the register array five long but not the function that stores it, and fixed that from the compiler's error. On our camera register 4 read `422` (MB), and asking for 6 registers still got exception 2.

## If something goes wrong

<details>
<summary><code>Could not connect to ... Is the app running, and is the port right?</code></summary>

Check that the app runs (`cam.sh list` shows it as running) and that its log says `Modbus TCP server on port 1502`. If you changed `Port`, give `plant.sh` the new one: `tools/plant.sh read 1503`. A firewall between your computer and the device can also block the port.

</details>

<details>
<summary><code>Could not listen on port 1502</code></summary>

The rest of the line says why. `Address already in use` means something else on the device already uses the port: another app, or the device itself. On some Axis devices, port 1502 is already taken. The app keeps running without a server; set `Port` to another number, from 1024 up, such as 1503, and it starts listening at once.

</details>

<details>
<summary>A Modbus tool says "illegal data address"</summary>

The tool probably numbers registers from 1. Ask for register 1 (or 30001) to get the app's input register 0, or switch the tool to addresses from 0.

</details>

<details>
<summary>The temperature reads 0 °C</summary>

The device has no chip temperature sensor that the app can read. The load and uptime still work.

</details>

<details>
<summary>The client is cut off after a minute</summary>

The app hangs up on a client that's silent for 60 seconds, and logs `was silent for 60 s; hanging up`. Poll more often than that, or reconnect when the connection closes, as PLCs do.

</details>

## Axis's examples

Axis's own example code for the same thing, to compare with:

- [`modbus-acap`](https://github.com/AxisCommunications/modbus-acap): sends AXIS Object Analytics events over Modbus, as a client or a server, with the libmodbus library.

## Next

Your Axis device answers a PLC. In [lesson 2](../02-modbus-client/README.md) it turns around and asks: it reads a PLC's registers, and turns a value into an event.
