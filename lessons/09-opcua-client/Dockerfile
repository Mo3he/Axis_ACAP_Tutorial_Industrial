# Industrial 9: the camera as an OPC UA client, with open62541.
# Build it with ./build.sh in this folder, or by hand as in Foundations lesson 1.
ARG ARCH=aarch64
ARG SDK_VERSION=12.10.0
ARG UBUNTU_VERSION=24.04

FROM docker.io/axisecp/acap-native-sdk:$SDK_VERSION-$ARCH-ubuntu$UBUNTU_VERSION

# 1. The SDK has no OPC UA library, so build open62541: a fixed version,
#    checked against its checksum, as a static library that is linked into
#    the app, installed in the SDK's sysroot, where pkg-config finds it.
#    Lessons 3 to 5 and 9 have this same step, so it's built once and then reused.
#    The client is part of the same library.
# A failed step in a pipe (|) stops the build.
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
RUN apt-get update && \
    apt-get install -y --no-install-recommends cmake python3 && \
    rm -rf /var/lib/apt/lists/*
ARG OPEN62541_VERSION=1.5.10
ARG OPEN62541_SHA256=b05e47734e2e39c0b00511ed6dc22e71f1b5bf7864b86280653a5128d171c0ed
WORKDIR /opt/build
RUN curl -fsSL -o open62541.tar.gz "https://github.com/open62541/open62541/archive/refs/tags/v$OPEN62541_VERSION.tar.gz" && \
    echo "$OPEN62541_SHA256  open62541.tar.gz" | sha256sum -c - && \
    tar -xzf open62541.tar.gz && \
    rm open62541.tar.gz
RUN . /opt/axis/acapsdk/environment-setup* && \
    cmake -S "open62541-$OPEN62541_VERSION" -B open62541-build \
        -D CMAKE_INSTALL_PREFIX="$SDKTARGETSYSROOT/usr" -D CMAKE_BUILD_TYPE=MinSizeRel \
        -D BUILD_SHARED_LIBS=OFF -D UA_BUILD_EXAMPLES=OFF \
        -D UA_ENABLE_SUBSCRIPTIONS_EVENTS=ON -D UA_NAMESPACE_ZERO=REDUCED && \
    cmake --build open62541-build -j "$(nproc)" && \
    cmake --install open62541-build

# 2. Build the app, as in every lesson. The camera shows the package's
#    LICENSE file, so open62541's license, and the notices of the small
#    libraries it bundles (its deps/ folder), are added to it, after the app's
#    own license. Each notice is the comment at the top of its file.
WORKDIR /opt/app
COPY app/ ./
RUN src="/opt/build/open62541-$OPEN62541_VERSION" && \
    { cat LICENSE; \
      printf '\n\n==== Third-party software in this package ====\n\n'; \
      printf 'open62541 %s, linked into the app.\n' "$OPEN62541_VERSION"; \
      printf 'Source: https://github.com/open62541/open62541/tree/v%s\n' "$OPEN62541_VERSION"; \
      printf 'License: Mozilla Public License 2.0, below. Its source, unchanged, is at the address above.\n\n'; \
      cat "$src/LICENSE"; \
      printf '\n\n---- Libraries bundled with open62541 (deps/) and linked into the app ----\n'; \
      for f in base64.c cj5.c dtoa.c itoa.c libc_time.c mp_printf.c musl_inet_pton.c parse_num.c \
               pcg_basic.c utf8.c yxml.h ziptree.c open62541_queue.h; do \
          printf '\n-- deps/%s --\n' "$f"; \
          awk 'NR == 1 && /^\/\// { line = 1 } line { if (!/^\/\//) exit; print; next } \
               /icens|Redistribution/ { seen = 1 } { print } seen && /\*\// { exit }' "$src/deps/$f"; \
      done; \
      printf '\n\n---- Apache License 2.0, for deps/pcg_basic.c ----\n\n'; \
      cat /usr/share/common-licenses/Apache-2.0; } > LICENSE.full && \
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
