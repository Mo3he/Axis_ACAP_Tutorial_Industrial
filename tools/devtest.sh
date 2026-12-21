#!/usr/bin/env bash
#
# Device-test the lesson packages: install each one on real cameras, run it,
# and check that it does what its lesson says. Writes device-tests.json in the
# format ../acap-sign.sh expects before it publishes a release.
#
#   tools/devtest.sh out/ CAM1 [CAM2 ...]
#
# Each CAM is user:password@address, optionally https://user:password@address.
# The tests use tools/plant.sh as the PLC, so Docker or Podman must run here,
# and the cameras must be reachable on the apps' ports (1502, 4840).
# Lesson 3 and 4 both use 4840: each app is stopped before the next starts.
# Packages for an architecture none of the cameras has are recorded as built
# but not device-tested (static_only).

set -uo pipefail
export CAM_QUIET=1 # cam.sh: no request echo in test output

[ $# -ge 2 ] || {
	sed -n '3,12p' "$0" | sed 's/^# \{0,1\}//'
	exit 1
}
DIR=$1
shift
CAMS=("$@")
FAILURES=()
DEVICES='[]'

sha256_of() { shasum -a 256 "$1" 2>/dev/null | cut -d' ' -f1 || sha256sum "$1" | cut -d' ' -f1; }

check() {
	local label=$1
	shift
	if "$@"; then
		echo "    ok   $label"
	else
		echo "    FAIL $label"
		FAILURES+=("$CAM_NAME: $label")
	fi
}

camera() {
	local spec=$1 scheme=http
	case "$spec" in https://*)
		scheme=https
		spec=${spec#https://}
		;;
	esac
	export CAM_SCHEME=$scheme CAM_INSECURE=1
	export CAM_USER=${spec%%:*}
	local rest=${spec#*:}
	export CAM_PASS=${rest%@*} CAM=${rest##*@}
}

cam() { "$(dirname "$0")/cam.sh" "$@"; }
api() {
	local p=$1
	shift
	curl -sk --anyauth -u "$CAM_USER:$CAM_PASS" "$@" "$CAM_SCHEME://$CAM$p"
}

# The app's own log lines, newest last.
app_log() { cam logs "$1" 2000 | grep -F "$1["; }

# Remembers the app's newest log line, so log_has only looks at what comes after.
mark_log() { MARK=$(app_log "$1" | tail -1); }

# Waits up to $3 seconds for a new line of the app's log to match $2.
log_has() {
	local app=$1 pattern=$2 wait=${3:-20} i
	for ((i = 0; i < wait; i += 3)); do
		app_log "$app" | awk -v mark="$MARK" 'mark == "" || seen { print } $0 == mark { seen = 1 }' |
			grep -q -- "$pattern" && return 0
		sleep 3
	done
	return 1
}

# True when the camera lists an event declared by app $1.
event_declared() {
	api /vapix/services -H 'Content-Type: application/soap+xml' \
		-d '<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope"><s:Body><GetEventInstances xmlns="http://www.axis.com/vapix/ws/event1"/></s:Body></s:Envelope>' |
		grep -q "<$1"
}

# This computer's address as the camera sees it, for servers the camera connects to.
host_ip() {
	ip -4 route get "$CAM" 2>/dev/null | sed -n 's/.* src \([0-9.]*\).*/\1/p' | head -1
}

set_param() { api '/axis-cgi/param.cgi?action=update' --get --data-urlencode "root.$1.$2=$3" >/dev/null; }
# True when setting $2 of app $1 is $3, after giving the app a moment.
param_is() {
	sleep 3
	[ "$(api "/axis-cgi/param.cgi?action=list&group=root.$1.$2" | sed 's/^[^=]*=//')" = "$3" ]
}

tested_archs=()
for spec in "${CAMS[@]}"; do
	camera "$spec"
	info=$(cam info) || {
		FAILURES+=("$CAM: cannot reach the camera")
		continue
	}
	arch=$(sed -n 's/.*Architecture=//p' <<<"$info")
	model=$(sed -n 's/.*ProdFullName=//p' <<<"$info")
	firmware=$(sed -n 's/.*Firmware.Version=//p' <<<"$info")
	soc=$(sed -n 's/.*Soc=//p' <<<"$info")
	CAM_NAME="$model ($soc, AXIS OS $firmware)"
	tested_archs+=("$arch")
	echo "== $CAM_NAME"

	for eap in "$DIR"/*_"$arch".eap; do
		[ -f "$eap" ] || continue
		app=$(tar xzf "$eap" -O manifest.json | sed -n 's/.*"appName": *"\([^"]*\)".*/\1/p' | head -1)
		echo "  -- $(basename "$eap") ($app)"
		# A copy with other vendor details can't be upgraded in place.
		cam remove "$app" >/dev/null 2>&1
		mark_log "$app"
		check installs sh -c "'$(dirname "$0")/cam.sh' install '$eap' | grep -q ': OK'"
		check starts sh -c "'$(dirname "$0")/cam.sh' start '$app' | grep -q ': OK'"
		case "$app" in
		ind_modbus)
			check 'listens on its port' log_has ind_modbus 'Modbus TCP server on port 1502'
			check 'serves its registers' sh -c "'$(dirname "$0")/plant.sh' read --once | grep -q 'input registers'"
			mark_log ind_modbus
			check 'takes a limit from Modbus' sh -c "'$(dirname "$0")/plant.sh' write 0 | grep -q 'is now 0'"
			check 'keeps it as its setting' param_is ind_modbus TooHotAbove 0
			check 'logs who set it' log_has ind_modbus 'TooHotAbove set to 0 °C by'
			check 'refuses a value out of range' sh -c "'$(dirname "$0")/plant.sh' write 999 | grep -q 'exception code 3'"
			"$(dirname "$0")/plant.sh" write 70 >/dev/null
			check 'declares its event' event_declared ind_modbus
			;;
		ind_plc)
			host=$(host_ip)
			"$(dirname "$0")/plant.sh" plc >/dev/null 2>&1 &
			plc=$!
			sleep 5
			mark_log ind_plc
			set_param ind_plc PlcPort 5020
			set_param ind_plc PlcAddress "$host"
			check 'connects to the PLC' log_has ind_plc "Connected to the PLC at $host:5020" 30
			check 'reads the level' log_has ind_plc 'Read [0-9]'
			mark_log ind_plc
			set_param ind_plc Register 50
			check "reports the PLC's refusal" log_has ind_plc 'exception 2, illegal data address'
			set_param ind_plc Register 0
			kill "$plc"
			wait "$plc" 2>/dev/null
			check 'notices the PLC is gone' log_has ind_plc "Lost the PLC\|Can't reach the PLC"
			set_param ind_plc PlcAddress ''
			check 'declares its event' event_declared ind_plc
			;;
		ind_overlay)
			# The settext call is documented by Axis but not yet device-tested: the app
			# logs it, and this case checks the log. Whether the text shows on the video,
			# and does not flash, is a visual check on the live view (lesson 8).
			host=$(host_ip)
			"$(dirname "$0")/plant.sh" plc >/dev/null 2>&1 &
			plc=$!
			sleep 5
			mark_log ind_overlay
			set_param ind_overlay PlcPort 5020
			set_param ind_overlay PlcAddress "$host"
			check 'connects to the PLC' log_has ind_overlay "Connected to the PLC at $host:5020" 30
			check 'reads the registers' log_has ind_overlay 'Read 3 register(s) from 0: [0-9]'
			check 'sets the overlay text (settext)' log_has ind_overlay 'Overlay text #D1 set (values): Tank [0-9]* pct  Temp [0-9.]* C'
			mark_log ind_overlay
			kill "$plc"
			wait "$plc" 2>/dev/null
			check 'notices the PLC is gone' log_has ind_overlay "Lost the PLC\|Can't reach the PLC"
			check 'shows the offline text' log_has ind_overlay 'Overlay text #D1 set (PLC offline): PLC offline'
			set_param ind_overlay PlcAddress ''
			;;
		ind_uaclient)
			# The overlay call is checked through the app's log, as for ind_overlay;
			# the plant's tank is rising or falling, so "Value high" is not checked here.
			host=$(host_ip)
			"$(dirname "$0")/plant.sh" opcua-plc >/dev/null 2>&1 &
			server=$!
			sleep 8
			mark_log ind_uaclient
			set_param ind_uaclient Endpoint "opc.tcp://$host:4840"
			check 'connects to the server' log_has ind_uaclient "Connected to the OPC UA server at opc.tcp://$host:4840" 30
			check 'gets a Good value' log_has ind_uaclient 'Level (ns=2;s=Tank/Level) = [0-9]*, Good'
			check 'sets the overlay text (settext)' log_has ind_uaclient 'Overlay text #D1 set (values): Level [0-9]*  Temp [0-9.]*  Count [0-9]*'
			mark_log ind_uaclient
			set_param ind_uaclient Nodes 'Level=ns=2;s=Tank/Level|Pressure=ns=2;s=Tank/Pressure|Ghost=ns=2;s=Tank/Missing'
			check 'shows a Bad node as --' log_has ind_uaclient 'Pressure (ns=2;s=Tank/Pressure) has status BadSensorFailure'
			check 'reports a missing node' log_has ind_uaclient 'Ghost (ns=2;s=Tank/Missing): BadNodeIdUnknown'
			check 'leaves the Bad value out of the text' log_has ind_uaclient 'Overlay text #D1 set (values): Level [0-9]*  Pressure --  Ghost --'
			mark_log ind_uaclient
			kill "$server"
			wait "$server" 2>/dev/null
			check 'notices the server is gone' log_has ind_uaclient "Lost the OPC UA server\|Can't reach the OPC UA server" 60
			check 'shows the offline text' log_has ind_uaclient 'Overlay text #D1 set (OPC UA offline): OPC UA offline'
			set_param ind_uaclient Nodes 'Level=ns=2;s=Tank/Level|Temp=ns=2;s=Tank/Temperature|Count=ns=2;s=Counter'
			set_param ind_uaclient Endpoint ''
			check 'declares its event' event_declared ind_uaclient
			;;
		ind_enip)
			host=$(host_ip)
			"$(dirname "$0")/plant.sh" enip >/dev/null 2>&1 &
			plc=$!
			sleep 20
			mark_log ind_enip
			set_param ind_enip PlcAddress "$host"
			check 'connects to the PLC' log_has ind_enip "Connected to the PLC at $host:44818" 30
			check 'reads the tags' log_has ind_enip 'Tank_Level [0-9]*, Temp [0-9.]*, Pump o[nf]*, Counter [0-9]'
			mark_log ind_enip
			set_param ind_enip Tags 'Tank_Level:DINT;Nope:DINT'
			check 'reports a tag the PLC does not have' log_has ind_enip "Can't open tag Nope"
			check 'still reads the other tag' log_has ind_enip '^Tank_Level [0-9]*$\|ind_enip.*: Tank_Level [0-9]*$'
			set_param ind_enip Tags 'Tank_Level:DINT;Temp:REAL;Pump:BOOL;Counter:DINT'
			mark_log ind_enip
			kill "$plc"
			wait "$plc" 2>/dev/null
			check 'notices the PLC is gone' log_has ind_enip "Lost the PLC\|Can't reach the PLC"
			set_param ind_enip PlcAddress ''
			;;
		ind_opcua)
			plant="$(dirname "$0")/plant.sh"
			check 'listens on its port' log_has ind_opcua 'OPC UA server at opc.tcp://<camera>:4840'
			check 'can be browsed' sh -c "'$plant' opcua browse | grep 'Camera/TooHotAbove .*writable' >/dev/null"
			mark_log ind_opcua
			check 'takes a limit from OPC UA' sh -c "'$plant' opcua write TooHotAbove 0 | grep -q 'is now 0'"
			check 'keeps it as its setting' param_is ind_opcua TooHotAbove 0
			check 'logs it' log_has ind_opcua 'TooHotAbove set to 0 °C by an OPC UA client'
			check 'refuses a value out of range' sh -c "'$plant' opcua write TooHotAbove 999 2>&1 | grep -q BadOutOfRange"
			check 'refuses to write a reading' sh -c "'$plant' opcua write Uptime 1 2>&1 | grep -q BadNotWritable"
			"$plant" opcua write TooHotAbove 70 >/dev/null
			;;
		ind_light)
			# Without a stack light in view the app sees "off"; the hub's suite
			# (tools/devtest/suites/ind_light) tests the lamps with a test screen.
			plant="$(dirname "$0")/plant.sh"
			check 'listens on its port' log_has ind_light 'OPC UA server at opc.tcp://<camera>:4840'
			check 'reads frames' log_has ind_light 'Camera 1, frames: [0-9]*x[0-9]* NV12'
			check 'serves the stack light' sh -c "'$plant' opcua browse | grep 'StackLight/State/EnumStrings .*off, red, amber, green' >/dev/null"
			;;
		ind_gauge)
			# Without a gauge in view the value stays uncertain or bad; the hub's
			# suite (tools/devtest/suites/ind_gauge) reads a test screen's gauge.
			plant="$(dirname "$0")/plant.sh"
			check 'listens on its port' log_has ind_gauge 'OPC UA server at opc.tcp://<camera>:4840'
			check 'reads frames' log_has ind_gauge 'Camera 1, frames: [0-9]*x[0-9]* NV12'
			check "serves the gauge's scale" sh -c "'$plant' opcua browse | grep 'Gauge/Value/EURange .*0.00 to 10.00' >/dev/null"
			check "serves the gauge's unit" sh -c "'$plant' opcua browse | grep 'Gauge/Value/EngineeringUnits .*bar (BAR)' >/dev/null"
			check 'accepts a new alarm limit' sh -c "'$plant' opcua write AlarmAbove 7.5 | grep -q 'AlarmAbove is now 7.50'"
			check 'refuses a limit off the scale' sh -c "'$plant' opcua write AlarmAbove 12 2>&1 | grep -q BadOutOfRange"
			"$plant" opcua write AlarmAbove 8 >/dev/null
			;;
		ind_alarms)
			# The default events; the hub's suite (tools/devtest/suites/ind_alarms)
			# switches virtual inputs and, with a test screen, raises tampering.
			plant="$(dirname "$0")/plant.sh"
			check 'lists its register map' log_has ind_alarms 'Address 2: Camera tampering (count only, channel 1)'
			check 'listens on its port' log_has ind_alarms 'Modbus TCP server on port 1502'
			check 'serves three events' sh -c "'$plant' alarms --once | grep -q 'serves 3 events'"
			;;
		ind_uaalarms)
			# The default events; the hub's suite (tools/devtest/suites/ind_uaalarms)
			# raises, ends and acknowledges alarms and, with a test screen, tampering.
			plant="$(dirname "$0")/plant.sh"
			check 'lists its alarms' log_has ind_uaalarms 'Alarm: Camera tampering (severity 800, happens)'
			check 'listens on its port' log_has ind_uaalarms 'OPC UA server at opc.tcp://<camera>:4840'
			check 'serves the alarm list' sh -c "'$plant' opcua alarms --once | grep -q 'The alarms on the list now'"
			;;
		esac
		cam stop "$app" >/dev/null 2>&1
	done
	DEVICES=$(jq --arg m "$model" --arg s "$soc" --arg f "$firmware" --arg a "$arch" \
		'. + [{model: $m, soc: $s, firmware: $f, arch: $a}]' <<<"$DEVICES")
done

static_only=()
for eap in "$DIR"/*.eap; do
	arch=${eap%.eap}
	arch=${arch##*_}
	[[ " ${tested_archs[*]} " == *" $arch "* ]] || static_only+=("$(basename "$eap")")
done

packages=$(for f in "$DIR"/*.eap; do jq -n --arg n "$(basename "$f")" --arg s "$(sha256_of "$f")" '{name: $n, sha256: $s}'; done | jq -s .)
failures=$(printf '%s\n' "${FAILURES[@]+"${FAILURES[@]}"}" | jq -R . | jq -s 'map(select(length > 0))')
jq -n --argjson packages "$packages" --argjson devices "$DEVICES" --argjson failures "$failures" \
	--arg static "${static_only[*]+"no test device for: ${static_only[*]}"}" \
	--arg at "$(date -u +%FT%TZ)" --arg host "$(hostname)" \
	'{repo: "Axis_ACAP_Tutorial_Industrial", passed: ($failures | length == 0), tested_at: $at, host: $host,
	  packages: $packages, devices: $devices, failures: $failures, static_only: $static}' >"$DIR/device-tests.json"

echo
if [ ${#FAILURES[@]} -eq 0 ]; then
	echo "PASSED: $DIR/device-tests.json"
else
	printf 'FAILED:\n'
	printf '  %s\n' "${FAILURES[@]}"
	exit 1
fi
