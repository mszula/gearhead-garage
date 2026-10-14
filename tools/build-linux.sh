#!/bin/sh
# Builds the Linux targets in Docker (Debian 11 images, see tools/docker/linux.Dockerfile):
#   tools/build-linux.sh [arm64|armhf|x86_64 ...]     (default: all three)
# arm64 and armhf are the PortMaster handhelds, x86_64 the Steam Deck and other PCs. The output
# is build/linux-ARCH/gearhead-garage; tools/package-portmaster.sh and tools/package-linux.sh
# make the packages. GHG_SCRIPTS="name ..." also runs those test scripts in the container
# (game data from GHG_DATA or ./data).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
[ $# -gt 0 ] || set -- arm64 armhf x86_64
for arch in "$@"; do
	case "$arch" in
	arm64) platform=linux/arm64 base=arm64v8/debian:bullseye-slim ;;
	armhf) platform=linux/arm/v7 base=arm32v7/debian:bullseye-slim ;;
	x86_64) platform=linux/amd64 base=debian:bullseye-slim ;;
	*) echo "unknown architecture $arch (arm64, armhf, x86_64)"; exit 1 ;;
	esac
	image="gearhead-build:$arch"
	if ! docker image inspect "$image" > /dev/null 2>&1; then
		docker build --platform "$platform" --build-arg BASE="$base" -t "$image" -f "$ROOT/tools/docker/linux.Dockerfile" "$ROOT/tools/docker"
	fi
	docker run --rm --platform "$platform" -v "$ROOT:/src" "$image" sh /src/tools/docker/linux-build.sh "$arch"
	if [ -n "${GHG_SCRIPTS:-}" ]; then
		data="$(cd "${GHG_DATA:-$ROOT/data}" && pwd -P)"
		docker run --rm --platform "$platform" -v "$ROOT:/src" -v "$data:/data:ro" -e GHG_DATA=/data \
			-e GHG_BIN="/src/build/linux-$arch/gearhead-garage" -e GHG_DEVICE="${GHG_DEVICE:-}" "$image" \
			sh /src/tests/run_all.sh $GHG_SCRIPTS
	fi
done
