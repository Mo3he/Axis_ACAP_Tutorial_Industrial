# Industrial 10: the camera reads tags from a ControlLogix PLC, with libplctag.
# Build it with ./build.sh in this folder, or by hand as in Foundations lesson 1.
ARG ARCH=aarch64
ARG SDK_VERSION=12.10.0
ARG UBUNTU_VERSION=24.04

FROM docker.io/axisecp/acap-native-sdk:$SDK_VERSION-$ARCH-ubuntu$UBUNTU_VERSION

# 1. The SDK has no EtherNet/IP library, so build libplctag: a fixed version,
#    checked against its checksum, as a static library that is linked into
#    the app, copied into the SDK's sysroot, where the compiler finds it.
#    The project's tests, examples and tools aren't needed. The SDK's compiler
#    warns about one line in libplctag's debug.c, and libplctag builds with
#    -Werror, so that one warning is left as a warning here (the app itself is
#    still built with -Werror).
# A failed step in a pipe (|) stops the build.
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
RUN apt-get update && \
    apt-get install -y --no-install-recommends cmake && \
    rm -rf /var/lib/apt/lists/*
ARG LIBPLCTAG_VERSION=2.7.3
ARG LIBPLCTAG_SHA256=e7d4b6571c1e71ab64daecb933a053feb3f898a5397b80e72363b9dc90e7aae4
WORKDIR /opt/build
RUN curl -fsSL -o libplctag.tar.gz "https://github.com/libplctag/libplctag/archive/refs/tags/v$LIBPLCTAG_VERSION.tar.gz" && \
    echo "$LIBPLCTAG_SHA256  libplctag.tar.gz" | sha256sum -c - && \
    tar -xzf libplctag.tar.gz && \
    rm libplctag.tar.gz
RUN . /opt/axis/acapsdk/environment-setup* && \
    cmake -S "libplctag-$LIBPLCTAG_VERSION" -B libplctag-build \
        -D CMAKE_INSTALL_PREFIX="$SDKTARGETSYSROOT/usr" -D CMAKE_BUILD_TYPE=MinSizeRel \
        -D BUILD_EXAMPLES=OFF -D BUILD_TESTS=OFF -D USE_MEM_SANITIZERS=OFF \
        -D CMAKE_C_FLAGS=-Wno-error=format-security && \
    cmake --build libplctag-build --target plctag_static -j "$(nproc)" && \
    install -D "$(find libplctag-build -name libplctag_static.a)" "$SDKTARGETSYSROOT/usr/lib/libplctag_static.a" && \
    install -D -m 644 "libplctag-$LIBPLCTAG_VERSION/src/libplctag/lib/libplctag.h" "$SDKTARGETSYSROOT/usr/include/libplctag.h"

# 2. Build the app, as in every lesson. The camera shows the package's
#    LICENSE file, so libplctag's license is added to it, after the app's own.
#    libplctag is dual licensed; this package uses it under the MPL 2.0.
WORKDIR /opt/app
COPY app/ ./
RUN src="/opt/build/libplctag-$LIBPLCTAG_VERSION" && \
    { cat LICENSE; \
      printf '\n\n==== Third-party software in this package ====\n\n'; \
      printf 'libplctag %s, linked into the app.\n' "$LIBPLCTAG_VERSION"; \
      printf 'Source: https://github.com/libplctag/libplctag/tree/v%s\n' "$LIBPLCTAG_VERSION"; \
      printf 'License: libplctag is available under the Mozilla Public License 2.0 or the GNU LGPL 2 or later.\n'; \
      printf 'This package uses it under the MPL 2.0, below. Its source, unchanged, is at the address above.\n\n'; \
      cat "$src/LICENSE-1.MPL"; } > LICENSE.full && \
    mv LICENSE.full LICENSE
# The manifest has placeholder vendor details. Set your own with
# VENDOR="Your Company" VENDOR_ID=<your Developer Mode vendorId> ./build.sh
ARG VENDOR
ARG VENDOR_ID
RUN if [ -n "$VENDOR" ]; then \
        jq --arg v "$VENDOR" '.acapPackageConf.setup.vendor = $v' manifest.json > m.tmp && mv m.tmp manifest.json; \
    fi && \
    if [ -n "$VENDOR_ID" ]; then \
        jq --arg id "$VENDOR_ID" '.acapPackageConf.setup.vendorId = $id' manifest.json > m.tmp && mv m.tmp manifest.json; \
    fi
RUN . /opt/axis/acapsdk/environment-setup* && acap-build .
