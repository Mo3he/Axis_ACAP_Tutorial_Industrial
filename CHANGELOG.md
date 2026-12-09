# Changelog

## Unreleased

- Industrial lesson 1: the camera as a Modbus TCP server. Its temperature, CPU load and uptime as input registers, a temperature limit as a holding register that a PLC can change and the app keeps as its setting, and a discrete input and a camera event, Too hot, above the limit. Written from the Modbus specification, without a library.
- Industrial lesson 2: the camera as a Modbus client. A thread of its own reads a PLC's holding register every PollSeconds and hands it to the main loop, which switches a camera event, Value high, above HighAbove. It logs a PLC's refusal by name, reconnects when the PLC is back, and logs each problem once.
- `tools/plant.sh` plays the plant side in a container, with Docker or Podman: `read` and `write` are the PLC for lesson 1, `plc` a simulated PLC with a tank and a pump for lesson 2.
