---
title: Industrial
---

## What you'll build

Seven apps that connect the camera to factory and building systems:

1. **A Modbus TCP server.** The camera as a Modbus device: a PLC reads its temperature, load and uptime, and sets a limit that switches a camera event.
2. **A Modbus client.** The camera reads a PLC and turns a value into a camera event.
3. **An OPC UA server.** The camera's readings and inputs in the plant's OPC UA address space.
4. **A stack light over OPC UA.** The camera reads a machine's stack light, which lamp, steady or blinking, and serves it as a standard multi-state value, with a status that says how sure it is.
5. **A gauge over OPC UA.** The camera reads a gauge's needle and serves it as a standard analog value, with its range and units.
6. **Alarms over Modbus.** Any camera events, such as inputs, tampering or a failed disk, chosen from the camera's own list, as Modbus discrete inputs and counters.
7. **Alarms over OPC UA.** Camera events as OPC UA alarms, with a time, a severity and a message, that stay on a SCADA system's alarm list until an operator acknowledges them.

## Before you start

Do [Foundations lessons](https://axis.mohome.net/Axis_ACAP_Tutorials/) 0 to 3 first (lesson 5, debugging, and lesson 6, coding with an AI assistant, are recommended too). This track uses the same computer setup, `build.sh`, `cam.sh` and `camera.env`, and builds on settings and events. Lessons 4 and 5 reuse the [OpenCV track](https://axis.mohome.net/Axis_ACAP_Tutorial_OpenCV/), and look at the track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) if you have no machine in view.

You don't need a PLC. `tools/plant.sh` runs the plant side, a Modbus client, simulated PLCs (Modbus, OPC UA and EtherNet/IP) and an OPC UA client, in a container with the Docker or Podman you already have.

Any Axis device with AXIS OS 11.11 up to 13 works. If your camera only accepts HTTPS, as new AXIS OS 13 cameras do, use `https://` and `-k` in the `curl` commands, as [Foundations lesson 0](https://axis.mohome.net/Axis_ACAP_Tutorials/00-setup/) explains.

## Try it first

Every lesson in this track is also published as a **signed, ready-to-install package** on the [releases page](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/releases). Install one from the camera's web interface (**Apps -> Add app**) to see what the lesson does before you build it yourself. Signed packages install on AXIS OS 12 and 13 without Developer Mode. Before you install your own build of the same lesson, remove the signed one (**Apps -> (app menu) -> Delete**): the two have different vendor IDs, and the camera won't replace one with the other (`Error: 27`).

## Modbus or OPC UA?

| | Modbus TCP (lessons 1, 2, 6, 8) | OPC UA (lessons 3 to 5, 7, 9) |
| --- | --- | --- |
| What's on the wire | Numbers at addresses; meaning comes from a register map | Named, typed values with units and timestamps, browsable |
| Found in | Almost every PLC, meter and drive, old and new | Newer PLCs, SCADA, MES and Industry 4.0 systems |
| Security | None: keep it on a closed network | Users, certificates and encryption, when set up |
| Code | Small enough to write yourself: the lessons do, in a few hundred lines | The standard is too big to write yourself: the lessons use open62541, a small, widely used library |

Many plants use both: Modbus to the field devices, OPC UA up to the plant systems.
