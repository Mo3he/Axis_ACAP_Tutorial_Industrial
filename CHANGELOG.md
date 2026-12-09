# Changelog

## Unreleased

- Industrial lesson 1: the camera as a Modbus TCP server. Its temperature, CPU load and uptime as input registers, a temperature limit as a holding register that a PLC can change and the app keeps as its setting, and a discrete input and a camera event, Too hot, above the limit. Written from the Modbus specification, without a library.
- `tools/plant.sh` plays the PLC in a container, with Docker or Podman: it reads the registers every second and writes the limit.
