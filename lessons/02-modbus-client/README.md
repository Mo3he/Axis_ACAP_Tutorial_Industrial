---
title: A Modbus client
summary: Your Axis device reads a PLC. It asks for a holding register every second, as a SCADA system does, and turns the value into an event that rules can act on.
time: 45 to 90 minutes
needs: Lesson 1
code: yes
---

# Lesson 2: A Modbus client

## What you'll learn

- How a **Modbus client** asks a PLC for a register, and reads the answer or the PLC's refusal
- How to do the waiting on a **thread of its own**, so the main loop never blocks on the network
- How to hand results from that thread to the main loop, and settings the other way
- How to keep going when the PLC goes away: reconnect, and log each problem once instead of every few seconds

## The idea

A plant's values live in its PLCs: tank levels, pressures, line speeds, counts. A SCADA system asks for them, over and over, and shows or acts on them. In lesson 1 your Axis device was asked; now it asks.

This app reads one holding register from a PLC every `PollSeconds`, and switches an event, **Value high**, on while the value is above `HighAbove`. Rules can then record video of the tank while it's nearly full, switch on a warning light, or show the level on the video.

You don't need a PLC: `tools/plant.sh plc` runs a simulated one. Its program is a tank that fills by 1 % a second and a pump that empties it by 2 % a second, switched on at 90 % and off at 20 %, so the level goes up and down between them about every two minutes:

| Address | Type | Holds |
| --- | --- | --- |
| 0 | Holding register | The tank's level in %, 0 to 100 |
| 0 | Coil | The pump: 1 is on. The PLC's program switches it, and so can anyone who writes it |

![1, every PollSeconds, the app's polling thread asks the PLC, or the simulated one from plant.sh plc on your computer, for holding register 0, the tank's level, and gets the value back. 2, the thread hands the value to the main loop with g_idle_add. 3, the main loop compares it with HighAbove and switches the camera's Value high event. 4, the settings, PlcAddress, PlcPort, Register and HighAbove, go to the main loop, which passes the PLC's address on to the thread.](images/how-it-works.webp)

## 1. Start the PLC

In a terminal, start the simulated PLC and leave it running. It prints the level every second:

```sh
cd ~/acap/Axis_ACAP_Tutorial_Industrial
tools/plant.sh plc
```

```text
A simulated PLC on port 5020: holding register 0 is the tank's level, coil 0 the pump. Ctrl+C stops.
level  51 %   pump off
level  52 %   pump off
```

It listens on port **5020** of your computer: the container's port is published there (`-p 5020:5020`), so the Axis device can reach it.

### Your computer's address

The Axis device connects to your computer, so it needs its IP address on the network:

<!-- tabs:os -->
### Windows

`ipconfig` in PowerShell, the **IPv4 Address** of your Wi-Fi or Ethernet adapter. (Not the WSL one: Docker Desktop and Podman pass the port on from Windows.)

### macOS

```sh
ipconfig getifaddr en0
```

### Linux

```sh
hostname -I
```

Use the first address.
<!-- /tabs -->

The examples use `192.168.2.14`; use yours.

## 2. Build, install and run

In a second terminal, load `camera.env` (it holds your camera's address and login), build the lesson, and tell the app where the PLC is:

<!-- tabs:install -->
### cam.sh

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/02-modbus-client
./build.sh
cam.sh install build/Industrial_2_Modbus_client_1_0_0_aarch64.eap
cam.sh start ind_plc
cam.sh set ind_plc PlcAddress 192.168.2.14
cam.sh set ind_plc PlcPort 5020
cam.sh follow ind_plc
```

### curl

```sh
. ~/acap/Axis_ACAP_Tutorials/camera.env
cd ~/acap/Axis_ACAP_Tutorial_Industrial/lessons/02-modbus-client
./build.sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" -F packfil=@build/Industrial_2_Modbus_client_1_0_0_aarch64.eap \
  "http://$CAM/axis-cgi/applications/upload.cgi"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/applications/control.cgi?action=start&package=ind_plc"
curl --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_plc.PlcAddress=192.168.2.14&root.Ind_plc.PlcPort=5020"
# cam.sh follow repeats this every 2 seconds and prints only new lines
curl -s --anyauth -u "$CAM_USER:$CAM_PASS" \
  "http://$CAM/axis-cgi/admin/systemlog.cgi" | grep -i ind_plc
```
<!-- /tabs -->

The other settings keep their defaults: `UnitId` 1, register 0, `HighAbove` 80, once a second. `PlcPort` defaults to 502, the port real PLCs use. The simulated PLC uses 5020, so you set it above. The app connects *out*, so unlike the server in lesson 1, it may use a port below 1024.

## What you should see

The app logs this:

```text
ind_plc[443396]: PLC (not set):502, unit 1, register 0 every 1 s; Value high above 80
ind_plc[443396]: Set PlcAddress to the PLC's address
ind_plc[443396]: PLC 192.168.2.14:5020, unit 1, register 0 every 1 s; Value high above 80
ind_plc[443396]: Connected to the PLC at 192.168.2.14:5020
ind_plc[443396]: Read 89
ind_plc[443396]: Value high is now ON (89, limit 80)
ind_plc[443396]: Value high is now OFF (80, limit 80)
ind_plc[443396]: Value high is now ON (81, limit 80)
```

The app logs the first value it reads, then each time Value high switches: a minute or two apart, as the tank fills and empties. To use the event, make a rule as in [Foundations lesson 3](https://axis.mohome.net/Axis_ACAP_Tutorials/03-events/), with **Industrial 2 Modbus client: Value high** as its condition.

## 3. Make it fail on purpose

A real plant loses connections, and PLCs say no. Try both, and watch the log:

<!-- tabs:fail -->
### cam.sh

```sh
cam.sh set ind_plc Register 50
cam.sh set ind_plc Register 0
```

### curl

```sh
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_plc.Register=50"
curl --anyauth -u "$CAM_USER:$CAM_PASS" "http://$CAM/axis-cgi/param.cgi?action=update&root.Ind_plc.Register=0"
```
<!-- /tabs -->

Then stop the PLC with Ctrl+C, wait a few seconds, and start it again. The app logs this:

```text
ind_plc[443396]: The PLC refused to read register 50: exception 2, illegal data address
ind_plc[443396]: Read 62
ind_plc[443396]: Lost the PLC: the PLC closed the connection
ind_plc[443396]: Can't reach the PLC at 192.168.2.14:5020: Could not connect to 192.168.2.14: Connection refused; trying again every 5 s
ind_plc[443396]: Connected to the PLC at 192.168.2.14:5020
ind_plc[443396]: Read 55
```

The simulated PLC has no register 50, so it answers with **exception 2**, the same answer your server gave in lesson 1. While the PLC is gone, the app tries again every 5 seconds, but logs the problem once: a log that repeats the same line every 5 seconds all night hides everything else in it. When the PLC is back, the app carries on by itself. The simulated tank starts again from 50 %.

## How the code works

The app is [`app/main.cpp`](app/main.cpp), in the same style as lesson 1.

### 1. A thread that may wait

Asking a PLC means waiting: for the connection, for the answer, for a timeout when the PLC is gone. The main loop must never wait like that, or settings and events would stop while it does. So the asking happens on a thread of its own, started once:

```cpp
GThread* poller = g_thread_new("poll", poll_plc, &app);
```

`poll_plc()` is a plain loop: connect if needed, ask, hand over the answer, wait `PollSeconds`, repeat. `GSocketClient` connects, with a timeout, so a PLC that doesn't answer costs at most `TIMEOUT_S` (5 seconds), not forever:

```cpp
GSocketClient* client = g_socket_client_new();
g_socket_client_set_timeout(client, TIMEOUT_S);
connection = g_socket_client_connect_to_host(client, config.address.c_str(), config.port, nullptr, &error);
```

`g_socket_client_connect_to_host()` takes a host name or an IP address, and the port. The timeout also applies to reading and writing on the connection it returns.

### 2. The request

`read_register()` builds the request byte by byte: the same 7-byte header as in lesson 1, then function 3, the register's address and how many registers:

```cpp
put16(request, transaction);
put16(request, 0);  // protocol: Modbus
put16(request, 6);  // 6 bytes follow
request.push_back(static_cast<uint8_t>(config.unit));
request.push_back(3);  // read holding registers
put16(request, static_cast<uint16_t>(config.reg));
put16(request, 1);  // one register
```

Each request gets the next **transaction ID**, and the app checks that the answer has the same one. With one request at a time it always does; the check catches a confused PLC or a gateway that mixed up answers, rather than using a value meant for someone else.

### 3. The answer, or a refusal

An answer to function 3 starts with `03`, then the number of bytes, then the value. A refusal starts with `83`, function 3 with its top bit set, then the exception code, as in lesson 1:

```cpp
if (pdu[0] == (3 | 0x80)) {  // an exception: the PLC said no, and why
```

A refusal is an *answer*: the connection is fine, the question was wrong. So the app keeps the connection and logs the reason, instead of hanging up and connecting again.

### 4. Handing results to the main loop

The thread doesn't touch the event or the app's state. It packs what it found in a `Result` and hands it to the main loop with `g_idle_add()`, as lesson 1's connection threads handed over a new setting:

```cpp
static void hand_over(App& app, bool ok, int value, const std::string& text) {
    g_idle_add(on_result, new Result{&app, ok, value, text});
}
```

`on_result()` runs on the main loop. It compares the value with `HighAbove`, switches the event when the answer changes, and deletes the `Result`.

### 5. Settings the other way

The settings arrive on the main loop, in `apply_settings()`, but the thread needs the PLC's address. `SharedConfig` keeps them behind a mutex, as `Registers` did in lesson 1, with a counter of how many times they changed:

```cpp
Config get(unsigned& changes) const {
    std::lock_guard<std::mutex> lock(mutex_);
    changes = changes_;
    return config_;
}
```

The thread remembers the count it connected with. When the count moves on, a setting changed: it closes the connection and connects again with the new ones. While it waits between requests, it checks the count every tenth of a second, so a new address takes effect at once, not after the next `PollSeconds` wait.

## Try it yourself

1. **Hysteresis.** (Switching on and off at two different levels.) Near 80 % a noisy value would switch Value high on and off again and again. Add a setting `OffBelow`, and switch the event off only below it: on above 80, off below 75.
2. **PLC lost.** While the PLC is gone, Value high keeps its last state, which may be wrong. Add a second stateful event, **PLC lost**, that's on while the app can't read the PLC. In a real plant, that one matters most.
3. **Two registers.** Read registers 0 and 1 in one request (count 2), and log both. The simulated PLC's register 1 is 0; extend `tools/plant/plc.py` to fill it.
4. **Take control.** Write coil 0, the pump, with function 5 when the level is above `HighAbove`. Before you do this with a real PLC, read the warning below.

> [!WARNING]
> An Axis device that *writes* to a real PLC can start pumps, motors and valves. Do it only on equipment you're allowed to control, after the plant's owners agree on what the device may write and when, and never as the only protection: PLCs have their own safety logic for a reason.

## Build it with AI

An AI assistant can explain this app, change it, and help when something breaks. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) sets up VS Code with GitHub Copilot for these repositories and shows how to review what it does; the prompts work in other AI assistants too. Try the *Change it* exercise below yourself first, then with the assistant, and compare.

**Understand it.** In **Ask** mode:

```text
Explain how lessons/02-modbus-client/app/main.cpp gets a value from the polling thread to the camera event, and why the thread doesn't send the event itself.
```

**Change it.** This is exercise 2 from *Try it yourself*. In **Agent** mode:

```text
In lessons/02-modbus-client, add a second stateful event, PLC lost, that is on while the app can't read the PLC and off once it reads a value again. Declare it like Value high. Then build the lesson with ./build.sh and fix any errors.
```

**Check its work** before you keep it:

- The event is sent from `on_result()`, on the main loop, not from `poll_plc()`.
- A refusal (exception 2) doesn't switch PLC lost on: the PLC answered.
- Stop and start `plant.sh plc`: PLC lost goes on, then off when the app reads again.

**When it goes wrong**, paste the exact lines, not a description of them:

```text
The app logs this:
<paste the lines>
```

> [!NOTE]
> **What we saw.** Copilot sent the event from `on_result()`, and on our camera PLC lost went on when the simulated PLC stopped, and off when it started again. But it also went on when the PLC refused a register (exception 2), which the second check above catches.

## If something goes wrong

<details>
<summary><code>Can't reach the PLC at ...: Connection refused</code></summary>

Nothing listens on that address and port: the PLC isn't running, or the port is wrong. Check that `plant.sh plc` runs, and that `PlcPort` is 5020 for it.

</details>

<details>
<summary><code>Can't reach the PLC at ...: No route to host</code>, or a timeout</summary>

Nothing answers at that address. Check that `PlcAddress` is your computer's address on the network, not `localhost` or `127.0.0.1`: on the Axis device, those mean the device itself. If the address is right but the connection times out, a firewall on your computer drops it; allow incoming connections on port 5020 in your firewall settings. On Windows and macOS you may get a question about it the first time.

</details>

<details>
<summary><code>The PLC refused to read register ...: exception 2</code></summary>

The PLC has no such register. Check its register map, and whether it numbers registers from 1, or as 40001: then the app's register 0 is the map's 1 or 40001.

</details>

<details>
<summary>Value high switches on and off again and again</summary>

The value is right at the limit, or noisy. Exercise 1, hysteresis, is the cure.

</details>

## Axis's examples

Axis's own example code for the same thing, to compare with:

- [`modbus-acap`](https://github.com/AxisCommunications/modbus-acap): in client mode, it writes AXIS Object Analytics events to a Modbus server, with the libmodbus library.

## Next

Your Axis device reads and is read over Modbus. In [lesson 3](../03-opcua-server/README.md) it joins the plant's OPC UA address space: values with names, types and timestamps, that a SCADA system can browse.
