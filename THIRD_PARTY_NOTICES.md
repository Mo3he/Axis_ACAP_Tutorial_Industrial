# Third-party notices

The lesson packages (`.eap`) link at run time against libraries that are part of AXIS OS (GLib, GIO, the C++ standard library, axevent, axparameter, vdostream), which are not distributed here. Libraries that lessons build into their packages are listed here, and their notices and licenses are added to the package's `LICENSE`, which the camera shows.

## Built into the lesson packages

| Component | License | In |
| --- | --- | --- |
| [open62541](https://github.com/open62541/open62541) 1.5.10, unchanged | MPL-2.0 | Lessons 3 to 5, and 7 |
| Libraries bundled with open62541 in its `deps/` folder: base64, cj5, dtoa, itoa, libc_time (musl), mp_printf, musl_inet_pton, parse_num, pcg_basic, utf8, yxml, ziptree, queue.h (OpenBSD) | BSD, MIT, Boost, Apache-2.0 (pcg_basic) and MPL-2.0; each file's notice is in the package's `LICENSE` | Lessons 3 to 5, and 7 |
| [OPC Foundation UA-Nodeset](https://github.com/OPCFoundation/UA-Nodeset) at commit 257db9a, the standard address space that open62541 builds into lesson 7 (`UA_NAMESPACE_ZERO=FULL`) | OPC Foundation MIT License 1.00 | Lesson 7 |
| [OpenCV](https://github.com/opencv/opencv) 4.11.0, modules core and imgproc, unchanged | Apache-2.0 | Lessons 4 and 5 |
| zlib, bundled with OpenCV | zlib License | Lessons 4 and 5 |

open62541, OpenCV and the node set are downloaded at build time, checked against their SHA-256 checksums, and built with the SDK. Their sources are at the addresses above; this repository doesn't change them.

## Used to build the lessons

| Component | License | Use |
| --- | --- | --- |
| [AXIS ACAP Native SDK](https://github.com/AxisCommunications/acap-native-sdk) container image | Axis license terms | Compiler, libraries and `acap-build`, downloaded at build time |

## Used by tools/plant.sh (on your computer, not distributed)

Installed in the plant container when `tools/plant.sh` builds it.

| Component | License |
| --- | --- |
| [Python](https://www.python.org/) container image | PSF License |
| [pymodbus](https://github.com/pymodbus-dev/pymodbus) | BSD 3-Clause |
| [asyncua](https://github.com/FreeOpcUa/opcua-asyncio) | LGPL-3.0-or-later |

## Used to build the website (development only, not distributed)

| Component | License |
| --- | --- |
| [marked](https://github.com/markedjs/marked) | MIT |
| [Playwright](https://github.com/microsoft/playwright) | Apache-2.0 |
| [sharp](https://github.com/lovell/sharp) | Apache-2.0 |

## References

The lesson code was written for this tutorial, from the [Modbus specifications](https://www.modbus.org/specs.php). Axis's [modbus-acap](https://github.com/AxisCommunications/modbus-acap) (Apache-2.0) does a similar job with the libmodbus library, and [opc-ua-server-acap](https://github.com/AxisCommunications/opc-ua-server-acap) with open62541.
