# Build environment for the Linux targets: Debian 11 (glibc 2.31, as old as the PortMaster
# firmwares and SteamOS need), GCC 10, CMake 3.18, SDL2 2.0.14 for its headers and to link.
# Debian 11 has left the mirrors: the packages come from the snapshot.debian.org date the image
# names in its sources.list (the versions it was built with), or else from archive.debian.org.
#   docker build --platform linux/arm64 --build-arg BASE=arm64v8/debian:bullseye-slim -t gearhead-build:arm64 -f linux.Dockerfile .
ARG BASE=debian:bullseye-slim
FROM ${BASE}
RUN if grep -q '^# deb http://snapshot.debian.org' /etc/apt/sources.list; then \
		sed -i -e 's|^deb |# deb |' -e 's|^# deb http://snapshot.debian.org|deb http://snapshot.debian.org|' /etc/apt/sources.list; \
	else \
		printf '%s\n' 'deb http://archive.debian.org/debian bullseye main' \
			'deb http://archive.debian.org/debian bullseye-updates main' \
			'deb http://archive.debian.org/debian-security bullseye-security main' > /etc/apt/sources.list; \
	fi \
	&& rm -f /etc/apt/sources.list.d/* \
	&& apt-get -o Acquire::Check-Valid-Until=false update \
	&& apt-get install -y --no-install-recommends g++ make cmake pkg-config libsdl2-dev file \
	&& rm -rf /var/lib/apt/lists/*
