#!/usr/bin/env sh
#
# Build every lesson for both architectures and collect the packages in ./out.
# For maintainers (releases and CI); learners use ./build.sh inside a lesson.
#
#   ./build-all.sh                     aarch64 and armv7hf
#   ARCHES=aarch64 ./build-all.sh      one architecture
#
# RUNTIME, VENDOR and VENDOR_ID are passed on to each lesson's build.sh.
# Release packages are built with the maintainer's vendor details:
#
#   VENDOR='<maintainer vendor>' VENDOR_ID=<maintainer vendorId> ./build-all.sh

set -eu

cd "$(dirname "$0")"
ARCHES=${ARCHES:-'aarch64 armv7hf'}

# Every lesson ships an identical build.sh; catch copies that drifted.
scripts=$(ls lessons/*/build.sh)
reference=$(echo "$scripts" | head -1)
for script in $scripts; do
	cmp -s "$reference" "$script" || {
		echo "Error: $script differs from $reference" >&2
		exit 1
	}
done

# GitHub sometimes limits the downloads of a library's source (429): wait and build again.
log=$(mktemp)
trap 'rm -f "$log" "$log.failed"' EXIT
build() {
	for wait in ${RETRY_WAITS:-60 180 300} no; do
		rm -f "$log.failed"
		{ ARCH=$2 "$1" 2>&1 || touch "$log.failed"; } | tee "$log"
		[ -e "$log.failed" ] || return 0
		if [ "$wait" = no ] || ! grep -q 'returned error: 429' "$log"; then
			return 1
		fi
		echo "GitHub limits the downloads: building $1 for $2 again in $wait s"
		sleep "$wait"
	done
}

rm -rf out
mkdir -p out
for script in $scripts; do
	for arch in $ARCHES; do
		build "$script" "$arch"
		cp "$(dirname "$script")"/build/*.eap out/
	done
done

echo
echo 'Packages in ./out:'
ls -1 out
