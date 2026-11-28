# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds GRUB 2.12 (x86_64-efi) with shorter ARP/TCP retries and the BootBox theme
FROM debian:13-slim
RUN apt-get update && apt-get install -y --no-install-recommends build-essential bison flex python3 gettext \
    xz-utils ca-certificates curl gawk autoconf automake autopoint pkg-config libfreetype-dev fonts-dejavu-core \
    patch python3-pil python3-fonttools python3-brotli librsvg2-bin \
 && rm -rf /var/lib/apt/lists/*
