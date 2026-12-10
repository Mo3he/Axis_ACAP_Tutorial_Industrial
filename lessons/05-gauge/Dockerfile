# Industrial 5: a dial gauge, read with OpenCV, as an OPC UA analog value.
# Build it with ./build.sh in this folder, or by hand as in Foundations lesson 1.
ARG ARCH=aarch64
ARG SDK_VERSION=12.10.0
ARG UBUNTU_VERSION=24.04

FROM docker.io/axisecp/acap-native-sdk:${SDK_VERSION}-${ARCH}-ubuntu${UBUNTU_VERSION}
ARG ARCH

# The two libraries are built with CMake; open62541 needs Python too.
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
RUN apt-get update && \
    apt-get install -y --no-install-recommends cmake python3 && \
    rm -rf /var/lib/apt/lists/*

# 1. OpenCV, built as in the OpenCV track: a fixed version, checked against
#    its checksum, with only the two parts the app uses (core and imgproc),
#    as a static library in the SDK's sysroot. The first build takes a few
#    minutes; later builds reuse it.
ARG OPENCV_VERSION=4.11.0
ARG OPENCV_SHA256=9a7c11f924eff5f8d8070e297b322ee68b9227e003fd600d4b8122198091665f
WORKDIR /opt/build
RUN curl -fsSL -o opencv.tar.gz "https://github.com/opencv/opencv/archive/${OPENCV_VERSION}.tar.gz" && \
    echo "${OPENCV_SHA256}  opencv.tar.gz" | sha256sum -c - && \
    tar -xzf opencv.tar.gz && \
    rm opencv.tar.gz
RUN . /opt/axis/acapsdk/environment-setup* && \
    if [ "$ARCH" = armv7hf ]; then \
        toolchain=arm-gnueabi.toolchain.cmake; \
    else \
        toolchain=aarch64-gnu.toolchain.cmake; \
    fi && \
    cmake -S "opencv-${OPENCV_VERSION}" -B opencv-build \
        -D CMAKE_TOOLCHAIN_FILE="$PWD/opencv-${OPENCV_VERSION}/platforms/linux/$toolchain" \
        -D CMAKE_C_COMPILER="${CC%-gcc*}-gcc" -D CMAKE_C_FLAGS="${CC#*-gcc}" \
        -D CMAKE_CXX_COMPILER="${CXX%-g++*}-g++" -D CMAKE_CXX_FLAGS="${CXX#*-g++}" \
        -D CMAKE_INSTALL_PREFIX="$SDKTARGETSYSROOT/usr" -D CMAKE_BUILD_TYPE=Release \
        -D BUILD_LIST=core,imgproc -D BUILD_SHARED_LIBS=OFF -D OPENCV_GENERATE_PKGCONFIG=ON \
        -D BUILD_TESTS=OFF -D BUILD_PERF_TESTS=OFF -D BUILD_EXAMPLES=OFF -D BUILD_opencv_apps=OFF \
        -D WITH_CAROTENE=OFF -D WITH_IPP=OFF -D WITH_ITT=OFF -D WITH_OPENCL=OFF \
        -D WITH_JPEG=OFF -D WITH_PNG=OFF -D WITH_TIFF=OFF -D WITH_WEBP=OFF -D WITH_OPENJPEG=OFF \
        -D WITH_OPENEXR=OFF -D WITH_FFMPEG=OFF -D WITH_GSTREAMER=OFF -D WITH_GTK=OFF \
        -D WITH_V4L=OFF -D WITH_PROTOBUF=OFF -D WITH_ADE=OFF && \
    cmake --build opencv-build -j "$(nproc)" && \
    cmake --install opencv-build

# 2. open62541, built as in lesson 3, also static.
ARG OPEN62541_VERSION=1.5.10
ARG OPEN62541_SHA256=b05e47734e2e39c0b00511ed6dc22e71f1b5bf7864b86280653a5128d171c0ed
WORKDIR /opt/build
RUN curl -fsSL -o open62541.tar.gz "https://github.com/open62541/open62541/archive/refs/tags/v${OPEN62541_VERSION}.tar.gz" && \
    echo "${OPEN62541_SHA256}  open62541.tar.gz" | sha256sum -c - && \
    tar -xzf open62541.tar.gz && \
    rm open62541.tar.gz
RUN . /opt/axis/acapsdk/environment-setup* && \
    cmake -S "open62541-${OPEN62541_VERSION}" -B open62541-build \
        -D CMAKE_INSTALL_PREFIX="$SDKTARGETSYSROOT/usr" -D CMAKE_BUILD_TYPE=MinSizeRel \
        -D BUILD_SHARED_LIBS=OFF -D UA_BUILD_EXAMPLES=OFF \
        -D UA_ENABLE_SUBSCRIPTIONS_EVENTS=ON -D UA_NAMESPACE_ZERO=REDUCED && \
    cmake --build open62541-build -j "$(nproc)" && \
    cmake --install open62541-build

# 3. Build the app, as in every lesson. The camera shows the package's
#    LICENSE file, so the licenses of OpenCV (and the zlib it bundles) and of
#    open62541 (and the small libraries in its deps/ folder) are added to it,
#    after the app's own license.
WORKDIR /opt/app
COPY app/ ./
RUN src="/opt/build/open62541-${OPEN62541_VERSION}" && \
    { cat LICENSE; \
      printf '\n\n==== Third-party software in this package ====\n\n'; \
      ocv="/opt/build/opencv-${OPENCV_VERSION}"; \
      printf 'OpenCV %s, modules core and imgproc, linked into the app.\n' "$OPENCV_VERSION"; \
      printf 'Source: https://github.com/opencv/opencv/tree/%s\n' "$OPENCV_VERSION"; \
      printf 'License: Apache License 2.0, at the end.\n\n'; \
      cat "$ocv/COPYRIGHT"; \
      printf '\n\n---- zlib, bundled with OpenCV and linked into the app ----\n\n'; \
      cat "$ocv/3rdparty/zlib/LICENSE"; \
      printf '\n\n==== open62541 %s, linked into the app ====\n' "$OPEN62541_VERSION"; \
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
      printf '\n\n---- Apache License 2.0, for OpenCV and deps/pcg_basic.c ----\n\n'; \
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
