<!-- SPDX-FileCopyrightText: 2026 Trap5 -->
<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Contributing

The BootBox is free software under the GNU General Public License, version 3 or later (`LICENSE`). The copyright
holder is Trap5.

By contributing (pull request, patch, file) you confirm that you wrote it yourself or have the right to submit it,
and you license it under the project's licences (code: GPL-3.0-or-later, documentation and images: CC BY-SA 4.0,
hardware: CERN-OHL-S-2.0). In addition you grant Trap5 a non-exclusive, perpetual, worldwide, irrevocable,
royalty-free right to use, modify and distribute your contribution under other licence terms as well, including
commercially. Your own rights to your contribution remain unaffected. Please sign off every commit
(`Signed-off-by: Name <mail>`, `git commit -s`).

Before a pull request, run the core tests (`bash tools/ci-core.sh`) and build the firmware
(`bash tools/build.sh firmware all`). Changes to the display should come with simulator screenshots
(`bash tools/build.sh sim`).
