#!/bin/sh
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# CI only: installs what tools/generate.sh needs into a Debian or Ubuntu container (the same as tools/Dockerfile).
#   sh tools/ci-deps.sh [extra packages]
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential cmake git ca-certificates nodejs npm python3 \
  python3-fonttools python3-brotli python3-pil python3-png python3-lz4 librsvg2-bin fonts-dejavu-core "$@" > /dev/null
npm install -g --silent lv_font_conv@1.5.2 > /dev/null
