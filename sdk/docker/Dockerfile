# SPDX-License-Identifier: MIT
# The EncoreOS native SDK as a container image: Retro68's image (Rez and
# the Mac resource includes, and the PowerPC toolchain for the app host)
# plus Clang for the x86-64 programs and the SDK itself.
#
#   docker build -f sdk/docker/Dockerfile --build-arg SDK=encoreos-sdk-VERSION.tar.gz .
FROM ghcr.io/autc04/retro68:latest
RUN apt-get update -q && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
        clang lld python3-pil python3-yaml pkg-config \
        libwayland-dev libwayland-bin libegl-dev libgles-dev && \
    rm -rf /var/lib/apt/lists/*
ARG SDK
ADD ${SDK} /opt/
RUN ln -s /opt/encoreos-sdk-* /opt/encoreos-sdk
ENV ENCORE_TOOLCHAIN=/opt/encoreos-sdk/sdk/cmake/encore.toolchain.cmake \
    ENCORE_APPHOST=/opt/encoreos-sdk/sdk/prebuilt/EncoreAppHost.bin \
    ENCORE_REZ=/Retro68-build/toolchain/bin/Rez \
    ENCORE_RINCLUDES=/Retro68-build/toolchain/RIncludes
LABEL org.opencontainers.image.source=https://github.com/Techniix/EncoreOS \
      org.opencontainers.image.description="EncoreOS native SDK: x86-64 Mac OS 9 applications" \
      org.opencontainers.image.licenses=MIT
