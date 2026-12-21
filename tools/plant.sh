#!/usr/bin/env sh
#
# The plant side of the Industrial lessons, in a container: what a PLC or a
# SCADA system would do, without the hardware. Uses Docker or Podman, like
# build.sh, and the camera address in CAM (from camera.env).
#
#   plant.sh read [PORT] [--once] read lesson 1's registers every second (or once)
#   plant.sh write VALUE [PORT]   set TooHotAbove, the limit in holding register 0
#   plant.sh plc                  a simulated PLC on port 5020, for lessons 2 and 8
#   plant.sh alarms [PORT] [--once]  poll lesson 6's alarms and print each change
#   plant.sh opcua browse [PORT]  list the camera's OPC UA nodes and values
#   plant.sh opcua watch [PORT]   print each change, as a SCADA system sees it
#   plant.sh opcua write NAME VALUE [PORT]  write a variable, such as TooHotAbove
#   plant.sh opcua alarms [PORT] [--once]  lesson 7: the alarm list, then each alarm event
#   plant.sh opcua ack NAME [PORT]  lesson 7: acknowledge an alarm
#   plant.sh opcua-plc            a simulated OPC UA server on port 4840, for lesson 9
#   plant.sh enip                 a simulated ControlLogix on port 44818, for lesson 10
#
# The first run builds the image (a minute; plant.sh enip a few minutes); later runs start at once.

set -eu

self="$(cd "$(dirname "$0")" && pwd)/$(basename "$0")"
cd "$(dirname "$0")/plant"
RUNTIME=${RUNTIME:-}
if [ -z "$RUNTIME" ]; then
	if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
		RUNTIME=docker
	elif command -v podman >/dev/null 2>&1; then
		RUNTIME=podman
	else
		echo 'Error: neither Docker nor Podman is running (see Foundations lesson 0)' >&2
		exit 1
	fi
fi

[ $# -ge 1 ] || {
	sed -n '7,18p' "$self" | sed 's/^# \{0,1\}//'
	exit 1
}

# Lesson 10's PLC is a C program built from source (libplctag's ab_server), so it
# has its own image; the first run takes a few minutes.
if [ "$1" = enip ]; then
	"$RUNTIME" build -q -t acap-tutorial-plant-enip -f Dockerfile.enip . >/dev/null
	tty=
	[ -t 0 ] && tty=-t
	# The camera connects to this computer, so the PLC's port is published.
	exec "$RUNTIME" run --rm --init -i $tty -p 44818:44818 acap-tutorial-plant-enip enip.py
fi

image=acap-tutorial-plant
# Rebuilds only when the files here changed; otherwise the cached image is used.
"$RUNTIME" build -q -t "$image" . >/dev/null

command=$1
shift
tty=
[ -t 0 ] && tty=-t
case "$command" in
read | write | alarms)
	: "${CAM:?Set CAM to the camera address first: . ~/acap/Axis_ACAP_Tutorials/camera.env}"
	exec "$RUNTIME" run --rm --init -i $tty "$image" modbus.py "$command" "$CAM" "$@"
	;;
opcua)
	: "${CAM:?Set CAM to the camera address first: . ~/acap/Axis_ACAP_Tutorials/camera.env}"
	[ $# -ge 1 ] || {
		echo 'Usage: plant.sh opcua browse|watch|write|alarms|ack ...' >&2
		exit 1
	}
	sub=$1
	shift
	exec "$RUNTIME" run --rm --init -i $tty "$image" opcua.py "$sub" "$CAM" "$@"
	;;
plc)
	# The camera connects to this computer, so the PLC's port is published.
	exec "$RUNTIME" run --rm --init -i $tty -p 5020:5020 "$image" plc.py
	;;
opcua-plc)
	# The camera connects to this computer, so the server's port is published.
	exec "$RUNTIME" run --rm --init -i $tty -p 4840:4840 "$image" opcua_plc.py
	;;
*)
	echo "Unknown command: $command" >&2
	exit 1
	;;
esac
