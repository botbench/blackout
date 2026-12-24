# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Xander Soldaat (electric tapioca)
# Build environment for Blackout: 64-bit ARM Linux, older glibc (2.36) than the MPC (2.39).
FROM docker.io/library/debian:bookworm-slim
RUN apt-get update -qq \
 && apt-get install -y -qq --no-install-recommends gcc libc6-dev libdrm-dev \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /work
