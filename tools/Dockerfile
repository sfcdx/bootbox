# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# Tools image for fonts, logos and the simulator (tools/generate.sh, tools/sim/build.sh)
FROM debian:13-slim
RUN apt-get update \
 && apt-get install -y --no-install-recommends build-essential cmake git ca-certificates nodejs npm \
    python3 python3-fonttools python3-brotli python3-pil python3-png python3-lz4 librsvg2-bin fonts-dejavu-core \
 && npm install -g lv_font_conv@1.5.2 \
 && rm -rf /var/lib/apt/lists/* /root/.npm
