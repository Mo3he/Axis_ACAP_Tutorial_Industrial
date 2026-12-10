# Industrial 7: camera alarms over OPC UA, with open62541's Alarms & Conditions.
# Build it with ./build.sh in this folder, or by hand as in Foundations lesson 1.
ARG ARCH=aarch64
ARG SDK_VERSION=12.10.0
ARG UBUNTU_VERSION=24.04

FROM docker.io/axisecp/acap-native-sdk:${SDK_VERSION}-${ARCH}-ubuntu${UBUNTU_VERSION}

# 1. open62541, as in lesson 3, with two more options: alarms
#    (UA_ENABLE_SUBSCRIPTIONS_ALARMS_CONDITIONS), and the full standard
#    address space (UA_NAMESPACE_ZERO=FULL), which has the alarm types. The
#    full address space is built from the OPC Foundation's node set, which
#    open62541 keeps as a git submodule, not in its download: so it's
#    downloaded too, at the commit open62541 1.5.10 uses, and checked.
# A failed step in a pipe (|) stops the build.
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
RUN apt-get update && \
    apt-get install -y --no-install-recommends cmake python3 && \
    rm -rf /var/lib/apt/lists/*
ARG OPEN62541_VERSION=1.5.10
ARG OPEN62541_SHA256=b05e47734e2e39c0b00511ed6dc22e71f1b5bf7864b86280653a5128d171c0ed
WORKDIR /opt/build
RUN curl -fsSL -o open62541.tar.gz "https://github.com/open62541/open62541/archive/refs/tags/v${OPEN62541_VERSION}.tar.gz" && \
    echo "${OPEN62541_SHA256}  open62541.tar.gz" | sha256sum -c - && \
    tar -xzf open62541.tar.gz && \
    rm open62541.tar.gz
ARG UA_NODESET_COMMIT=257db9ad98ee7ba4b67d3500b54bfc9d744a36af
ARG UA_NODESET_SHA256=b8ab371bb616dcc09d4f001a7e3a9ac925e347a9061c39cf971912263d21a395
RUN curl -fsSL -o ua-nodeset.tar.gz "https://github.com/OPCFoundation/UA-Nodeset/archive/${UA_NODESET_COMMIT}.tar.gz" && \
    echo "${UA_NODESET_SHA256}  ua-nodeset.tar.gz" | sha256sum -c - && \
    mkdir -p "open62541-${OPEN62541_VERSION}/deps/ua-nodeset" && \
    tar -xzf ua-nodeset.tar.gz --strip-components=1 -C "open62541-${OPEN62541_VERSION}/deps/ua-nodeset" && \
    rm ua-nodeset.tar.gz
RUN . /opt/axis/acapsdk/environment-setup* && \
    cmake -S "open62541-${OPEN62541_VERSION}" -B open62541-build \
        -D CMAKE_INSTALL_PREFIX="$SDKTARGETSYSROOT/usr" -D CMAKE_BUILD_TYPE=MinSizeRel \
        -D BUILD_SHARED_LIBS=OFF -D UA_BUILD_EXAMPLES=OFF \
        -D UA_ENABLE_SUBSCRIPTIONS_EVENTS=ON -D UA_ENABLE_SUBSCRIPTIONS_ALARMS_CONDITIONS=ON -D UA_NAMESPACE_ZERO=FULL && \
    cmake --build open62541-build -j "$(nproc)" && \
    cmake --install open62541-build

# 2. Build the app, as in every lesson. The camera shows the package's
#    LICENSE file, so open62541's license, the notices of the small libraries
#    it bundles (its deps/ folder), and the OPC Foundation's license for the
#    node set, whose address space is built into the app, are added to it.
#    Each notice is the comment at the top of its file.
WORKDIR /opt/app
COPY app/ ./
RUN src="/opt/build/open62541-${OPEN62541_VERSION}" && \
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
      printf '\n\n---- The OPC Foundation node set (deps/ua-nodeset), built into the app ----\n'; \
      printf 'Source: https://github.com/OPCFoundation/UA-Nodeset/tree/%s\n\n' "$UA_NODESET_COMMIT"; \
      sed -n '/<!--/,/-->/{/<!--/d;/-->/q;p}' "$src/deps/ua-nodeset/Schema/Opc.Ua.NodeSet2.xml"; \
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
