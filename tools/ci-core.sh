#!/bin/bash
# Core tests on the host with AddressSanitizer and UBSan (the same locally, in the cluster and in CI).
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -g \
    -Ifirmware/components/core/include tests/test_core.c firmware/components/core/bb_core.c -o build/test_core
./build/test_core
