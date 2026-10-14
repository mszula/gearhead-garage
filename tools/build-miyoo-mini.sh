#!/bin/sh
# Miyoo Mini build in Docker; then runs the result in an emulated ARMv7 Debian when that image is present.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
docker run --rm --platform linux/amd64 -v "$ROOT:/src" aemiii91/miyoomini-toolchain:latest sh /src/tools/docker/miyoo-mini.sh
if docker image inspect arm32v7/debian:bullseye-slim >/dev/null 2>&1; then
	docker run --rm --platform linux/arm/v7 -v "$ROOT/build/miyoo-mini:/b:ro" -w /tmp arm32v7/debian:bullseye-slim \
		sh -c '/b/cxx-check && /b/gearhead-tests'
fi
