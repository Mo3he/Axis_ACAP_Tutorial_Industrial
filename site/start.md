---
title: Industrial
---

## What you'll build

Five apps that connect the camera to factory and building systems:

1. **A Modbus TCP server.** The camera as a Modbus device: a PLC reads its temperature, load and uptime, and sets a limit that switches a camera event.
2. **A Modbus client.** The camera reads a PLC and turns a value into a camera event.
3. **An OPC UA server.** The camera's readings and inputs in the plant's OPC UA address space.
4. **OPC UA from vision.** What the camera sees, a color check and a gauge reading, as OPC UA values.
5. **Alarms.** Camera events, such as motion, inputs and tampering, as Modbus inputs and OPC UA values and events, for alarm lists.

## Before you start

Do [Foundations lessons](https://axis.mohome.net/Axis_ACAP_Tutorials/) 0 to 3 first (lesson 5, debugging, and lesson 6, coding with an AI assistant, are recommended too). This track uses the same computer setup, `build.sh`, `cam.sh` and `camera.env`, and builds on settings and events. Lesson 4 reuses the [OpenCV track](https://axis.mohome.net/Axis_ACAP_Tutorial_OpenCV/).

You don't need a PLC. `tools/plant.sh` runs the plant side, a Modbus client, a simulated PLC and an OPC UA client, in a container with the Docker or Podman you already have.

Any Axis device with AXIS OS 11.11 up to 13 works. If your camera only accepts HTTPS, as new AXIS OS 13 cameras do, use `https://` and `-k` in the `curl` commands, as [Foundations lesson 0](https://axis.mohome.net/Axis_ACAP_Tutorials/00-setup/) explains.

## Modbus or OPC UA?

| | Modbus TCP (lessons 1, 2) | OPC UA (lessons 3 to 5) |
| --- | --- | --- |
| What's on the wire | Numbers at addresses; meaning comes from a register map | Named, typed values with units and timestamps, browsable |
| Found in | Almost every PLC, meter and drive, old and new | Newer PLCs, SCADA, MES and Industry 4.0 systems |
| Security | None: keep it on a closed network | Users, certificates and encryption, when set up |
| Effort | A few hundred lines, no library | A library (open62541) |

Many plants use both: Modbus to the field devices, OPC UA up to the plant systems.
