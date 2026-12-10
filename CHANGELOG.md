# Changelog

## Unreleased

- Industrial lesson 1: the camera as a Modbus TCP server. Its temperature, CPU load and uptime as input registers, a temperature limit as a holding register that a PLC can change and the app keeps as its setting, and a discrete input and a camera event, Too hot, above the limit. Written from the Modbus specification, without a library.
- Industrial lesson 2: the camera as a Modbus client. A thread of its own reads a PLC's holding register every PollSeconds and hands it to the main loop, which switches a camera event, Value high, above HighAbove. It logs a PLC's refusal by name, reconnects when the PLC is back, and logs each problem once.
- Industrial lesson 3: the camera as an OPC UA server, with open62541 1.5.10, built from source in the Dockerfile and linked statically, its license and those of its bundled libraries added to the package's LICENSE. A Camera object holds Temperature, CpuLoad, Uptime, TooHot, the writable TooHotAbove, which the app keeps as its setting and checks (BadOutOfRange, BadTypeMismatch), and an InputN variable for each digital input. The server runs on the main loop, without threads.
- Industrial lesson 4: a stack light over OPC UA. A video thread measures each lamp's box with OpenCV 4.11.0 and hands it to the main loop, which decides from 4 seconds of frames which lamp is lit, steady or blinking, checks its color, and serves it as a MultiStateDiscreteType with its names, with a status: Good, Uncertain (wrong color, or no color in night mode), UncertainLastUsableValue while it changes, BadWaitingForInitialData and BadSensorFailure. A settings page to draw the lamp boxes.
- `tools/plant.sh opcua` shows each value's status when it isn't Good, and the properties of variables, such as EnumStrings.
- `tools/plant.sh` plays the plant side in a container, with Docker or Podman: `read` and `write` are the PLC for lesson 1, `plc` a simulated PLC with a tank and a pump for lesson 2, and `opcua browse`, `watch` and `write` an OPC UA client for lesson 3.
- Lesson 1: after it couldn't listen on a new port, setting the old port again now listens there again.
