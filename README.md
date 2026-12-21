# ACAP Tutorials: Industrial

[![Build](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/actions/workflows/build.yml/badge.svg)](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/actions/workflows/build.yml)
[![License](https://img.shields.io/github/license/Mo3he/Axis_ACAP_Tutorial_Industrial?style=flat)](LICENSE)
[![Super-Linter](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/actions/workflows/super-linter.yml/badge.svg)](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/actions/workflows/super-linter.yml)
[![Sponsor](https://img.shields.io/badge/Sponsor%20My%20Work-EA4AAA?style=flat&logo=github&logoColor=white)](https://github.com/sponsors/Mo3he)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-FFDD00?style=flat&logo=buy-me-a-coffee&logoColor=black)](https://www.buymeacoffee.com/mo3he)

Hands-on tutorials that connect Axis devices to factory and building systems with [ACAP](https://developer.axis.com/acap/): serve the camera's readings over Modbus TCP and OPC UA, read a PLC over Modbus TCP, OPC UA or EtherNet/IP, show its values on the video, and send what the camera sees and its alarms to the plant. No PLC needed: `tools/plant.sh` runs a simulated one in a container.

**[Read the tutorials](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/)**

-----
> **Disclaimer:** Independent, community-developed tutorials. Not an official
> Axis product and not affiliated with, endorsed by, or supported by Axis
> Communications AB. Use at your own risk.

## Overview

This is the Industrial track of the [ACAP tutorials](https://github.com/Mo3he/Axis_ACAP_Tutorials). Do the Foundations lessons there first: this track uses the same setup, `build.sh`, `cam.sh` and `camera.env`.

| Lesson | You learn to |
| --- | --- |
| [1. A Modbus TCP server](lessons/01-modbus-server/README.md) | Serve the camera's readings as Modbus registers, take a limit back from a PLC, and send a camera event above it |
| [2. A Modbus client](lessons/02-modbus-client/README.md) | Read a PLC's register from a thread of its own, turn the value into a camera event, and keep going when the PLC goes away |
| [3. An OPC UA server](lessons/03-opcua-server/README.md) | Serve the camera's readings and inputs as named OPC UA variables with open62541, take a limit back, and refuse bad writes with a status code |
| [4. A stack light over OPC UA](lessons/04-stack-light/README.md) | Read a stack light with OpenCV, steady or blinking, and serve it as a standard multi-state value with a status: Good, Uncertain or Bad |
| [5. A gauge over OPC UA](lessons/05-gauge/README.md) | Read a dial gauge's needle and serve it as a standard analog value, with its scale, its unit as a UNECE code, and a status when the needle is off the scale or hidden |
| [6. Camera alarms over Modbus](lessons/06-alarms/README.md) | Serve any camera events, chosen from the camera's own list, as Modbus discrete inputs and counters a polling PLC never misses |
| [7. Camera alarms over OPC UA](lessons/07-opcua-alarms/README.md) | Serve camera events as OPC UA alarms, with a time, a severity and a message, that stay on a SCADA system's alarm list until an operator acknowledges them |
| [8. PLC values on the video](lessons/08-plc-overlay/README.md) | Read several PLC values in one Modbus request and show them as one line of text on the video with the camera's dynamic text, once a second. The overlay call is documented by Axis but not yet device-tested |
| [9. An OPC UA client](lessons/09-opcua-client/README.md) | Connect to an OPC UA server, subscribe to named nodes, show their values on the video, and never show a node with a Bad status as a number |
| [10. EtherNet/IP tags](lessons/10-enip-tags/README.md) | Read named tags (DINT, REAL, BOOL) from a ControlLogix PLC over EtherNet/IP with the libplctag library, and log the values when they change. Tested against libplctag's simulated ControlLogix, not a real PLC |

The vision lessons need something to look at. The track's [control panel](https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/panel/) is a machine's panel on a phone, a tablet or a second screen, with a stack light, a pressure gauge and a display, and an Auto mode that runs a machine by itself.

## Compatibility

| | |
| --- | --- |
| AXIS OS | 11.11 up to 13. AXIS OS 13 needs [Developer Mode](https://axis.mohome.net/Axis_ACAP_Tutorials/00-setup/) for apps you build yourself. |
| Devices | Any Axis device. Cameras without a chip temperature sensor read 0 °C. |
| Architectures | `aarch64` (default) and `armv7hf` (`ARCH=armv7hf ./build.sh`). |
| Your computer | Windows 10/11 (WSL 2), Linux, macOS (Intel and Apple silicon), with Docker or Podman |

Tested on AXIS OS 11.11, 12.11 and 13.

## Installation

Set up your computer and camera with [Foundations lesson 0](https://axis.mohome.net/Axis_ACAP_Tutorials/00-setup/), then build any lesson:

```sh
cd ~/acap
git clone https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial.git
cd Axis_ACAP_Tutorial_Industrial/lessons/01-modbus-server
./build.sh
cam.sh install build/Industrial_1_Modbus_server_1_0_0_aarch64.eap
cam.sh start ind_modbus
```

Signed, ready-to-install packages of every lesson are published on the [releases page](https://github.com/Mo3he/Axis_ACAP_Tutorial_Industrial/releases).

### With an AI assistant

The repository is set up for VS Code and AI coding assistants such as GitHub Copilot: [`AGENTS.md`](AGENTS.md) tells an assistant how the lessons build and run, `tools/sdk-headers.sh` copies the SDK's header files into `.sdk/` for code completion, and `.vscode/` has tasks to build, install and read the log. Every lesson ends with a *Build it with AI* section. [Foundations lesson 6](https://axis.mohome.net/Axis_ACAP_Tutorials/06-ai/) explains it all; run `tools/sdk-headers.sh` once in this repository too.

## Configuration

The apps are configured in the camera's web interface (**Apps -> (app) -> Settings**) or with `cam.sh set`; the lesson pages describe every setting. `tools/plant.sh` uses the camera address in `CAM`, from `camera.env`. The tools read the same environment variables as in the [Foundations repository](https://github.com/Mo3he/Axis_ACAP_Tutorials#configuration).

## Ports & security

- Lessons 1 and 6 open **TCP port 1502** (the `Port` setting) for Modbus TCP. Modbus has **no login and no encryption**: anyone who can reach the port can read the registers, and in lesson 1 change `TooHotAbove`. Use it on a closed control network, as Modbus devices are, and never expose the port to the internet.
- Lesson 2 connects out to the PLC at `PlcAddress` and `PlcPort` (502 by default), and listens on nothing.
- Lessons 3 to 5 and 7 open **TCP port 4840** (the `Port` setting) for OPC UA, with security mode **None** and **anonymous** access: like Modbus, anyone who can reach the port can read the values, change `TooHotAbove` or `AlarmAbove`, or acknowledge alarms, and nothing is encrypted. The same rules apply: a closed control network only.
- All apps run as the camera's unprivileged app user, never as root, which is why they use port 1502 instead of Modbus's own 502.

## How it works

```text
Axis_ACAP_Tutorial_Industrial/
├── build-all.sh          maintainers: build every lesson into ./out (releases, CI)
├── lessons/NN-name/      one self-contained app per lesson
│   ├── README.md         the lesson text (also rendered on the website)
│   ├── build.sh          builds this lesson into ./build (identical in every lesson)
│   ├── Dockerfile        builds the app
│   ├── app/              manifest.json, LICENSE, Makefile, C++ code
│   └── images/           SVG diagrams and WebP images used by the lesson
├── tools/
│   ├── cam.sh            install, start, stop, logs and settings over VAPIX
│   ├── devtest.sh        installs every lesson on real cameras and checks it works
│   ├── plant.sh          the plant side, in a container: a Modbus client, simulated PLCs and an OPC UA client
│   ├── plant/            its Dockerfile and Python scripts
│   └── build-site.mjs    builds the website in docs/ from the lesson READMEs
├── site/                 website config, start page and styles
└── docs/                 the generated website (served at axis.mohome.net)
```

## Build from source

```sh
lessons/01-modbus-server/build.sh            # one lesson, into lessons/01-modbus-server/build
./build-all.sh                               # every lesson, both architectures, into ./out
RUNTIME=podman ./build-all.sh                # force Podman
```

### Website

```sh
npm ci
npm run site
```

Commit the regenerated `docs/` together with the change.

### Releases

```sh
VENDOR='<maintainer vendor>' VENDOR_ID=<maintainer vendorId> ./build-all.sh
tools/devtest.sh out 'user:password@camera1'
```

The packages and `out/device-tests.json` go on a draft GitHub release, which the maintainer's signing tools sign and publish. See [CONTRIBUTING.md](CONTRIBUTING.md) to add a lesson.

## Links

- Tutorials website: <https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/>
- Foundations: <https://axis.mohome.net/Axis_ACAP_Tutorials/>
- Modbus specification: <https://www.modbus.org/specs.php>
- ACAP documentation: <https://developer.axis.com/acap/>
- ACAP Native SDK examples: <https://github.com/AxisCommunications/acap-native-sdk-examples>
- More Axis projects: <https://axis.mohome.net/>
- Axis Communications: <https://www.axis.com/>

## License

The code and text in this repository are licensed under BSD 3-Clause (see [LICENSE](LICENSE)). Lesson 1 uses no third-party code; `tools/plant` installs pymodbus (BSD 3-Clause) and asyncua (LGPL-3.0-or-later) in its container, which isn't part of any package. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
