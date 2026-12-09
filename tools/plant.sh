#!/usr/bin/env sh
#
# The plant side of the Industrial lessons, in a container: what a PLC or a
# SCADA system would do, without the hardware. Uses Docker or Podman, like
# build.sh, and the camera address in CAM (from camera.env).
#
#   plant.sh read [PORT] [--once] read lesson 1's registers every second (or once)
#   plant.sh write VALUE [PORT]   set TooHotAbove, the limit in holding register 0
#
# The first run builds the image (a minute); later runs start at once.

set -eu

cd "$(dirname "$0")/plant"
RUNTIME=${RUNTIME:-}
if [ -z "$RUNTIME" ]; then
	if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
		RUNTIME=docker
	elif command -v podman >/dev/null 2>&1; then
		RUNTIME=podman
	else
		echo "Error: neither Docker nor Podman is running (see Foundations lesson 0)" >&2
		exit 1
	fi
fi

[ $# -ge 1 ] || {
	sed -n '7,10p' "$0" | sed 's/^# \{0,1\}//'
	exit 1
}
: "${CAM:?Set CAM to the camera address first: . ~/acap/camera.env}"

image=acap-tutorial-plant
# Rebuilds only when the files here changed; otherwise the cached image is used.
"$RUNTIME" build -q -t "$image" . >/dev/null

command=$1
shift
case "$command" in
read | write)
	tty=
	[ -t 0 ] && tty=-t
	exec "$RUNTIME" run --rm --init -i $tty "$image" modbus.py "$command" "$CAM" "$@"
	;;
*)
	echo "Unknown command: $command" >&2
	exit 1
	;;
esac
