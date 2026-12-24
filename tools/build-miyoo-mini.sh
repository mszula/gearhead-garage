#!/bin/sh
# Miyoo Mini build in Docker (tools/docker/miyoo-mini.sh): the SDL 1.2 game in build/miyoo-mini, the
# null platform in build/miyoo-mini-null. Then, when the arm32v7/debian image is present, the unit
# tests under ARMv7 emulation; GHG_SCRIPTS="name ..." also runs those test scripts there (game data
# from GHG_DATA or ./data; SDL's dummy drivers, the toolchain's libSDL in build/miyoo-mini/lib).
# The toolchain image by its digest, the same as in .github/workflows/build.yml.
set -e
IMAGE="aemiii91/miyoomini-toolchain@sha256:e5123590ad75d27f0f4c91196e3119a255cad45f3ae15243e29a8e0a2ec50132"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
docker run --rm --platform linux/amd64 -v "$ROOT:/src" "$IMAGE" sh -c \
	'sh /src/tools/docker/miyoo-mini.sh && mkdir -p /src/build/miyoo-mini/lib &&
	 cp -L /opt/miyoomini-toolchain/arm-linux-gnueabihf/libc/usr/lib/libSDL-1.2.so.0 /src/build/miyoo-mini/lib/'
if docker image inspect arm32v7/debian:bullseye-slim >/dev/null 2>&1; then
	docker run --rm --platform linux/arm/v7 -v "$ROOT/build/miyoo-mini:/b:ro" -w /tmp arm32v7/debian:bullseye-slim \
		sh -c '/b/cxx-check && /b/gearhead-tests'
	if [ -n "${GHG_SCRIPTS:-}" ]; then
		data="$(cd "${GHG_DATA:-$ROOT/data}" && pwd -P)"
		docker run --rm --platform linux/arm/v7 -v "$ROOT:/src" -v "$data:/data:ro" -e GHG_DATA=/data \
			-e GHG_BIN=/src/build/miyoo-mini/gearhead-garage -e LD_LIBRARY_PATH=/src/build/miyoo-mini/lib \
			-e GHG_DEVICE="${GHG_DEVICE:-}" arm32v7/debian:bullseye-slim sh /src/tests/run_all.sh $GHG_SCRIPTS
	fi
fi
