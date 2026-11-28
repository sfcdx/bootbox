#!/bin/bash
# SPDX-FileCopyrightText: 2026 Trap5
# SPDX-License-Identifier: GPL-3.0-or-later
# GRUB 2.12 for the BootBox: 10 instead of 40 ARP and TCP SYN attempts (about 5 s instead of 31 s when the box is
# unreachable), 15 instead of 40 rounds waiting for data (a little over 8 s instead of 31 s when the box hangs). DHCP
# stays as it is (its own loop in bootp.c; some network cards need a few seconds for the link).
# Look (patches/bootbox-ui.patch): menu tiles side by side (boot_menu horizontal), splash image centred
# (background_image -m center), text over the splash muted (bootbox_stumm=1), left/right arrows select, any key opens
# the menu. The theme (grub/theme/theme.py) is a memdisk inside BOOTX64.EFI: (memdisk)/bootbox.
# The variable bootbox_stumm and the file names in the memdisk are part of the interface to the grub.cfg the box
# writes and stay as they are, so boot loaders that are already installed keep working.
#   bash tools/build.sh grub
set -euo pipefail
cd "$(dirname "$0")/../.."
R="$PWD"
OWNER="$(stat -c %u:%g .)"
trap 'chown -R "$OWNER" build 2> /dev/null || true' EXIT
S=build/grub-src
A=build/grub
mkdir -p "$S" "$A"
# the GNU server is sometimes unreachable: try mirrors too, the checksum below decides
for url in https://ftp.gnu.org/gnu/grub/grub-2.12.tar.xz https://ftpmirror.gnu.org/grub/grub-2.12.tar.xz \
           https://mirrors.kernel.org/gnu/grub/grub-2.12.tar.xz; do
    [ -f "$S/grub-2.12.tar.xz" ] && break
    curl -sSfL --connect-timeout 20 --retry 2 -o "$S/grub-2.12.tar.xz.part" "$url" \
        && mv "$S/grub-2.12.tar.xz.part" "$S/grub-2.12.tar.xz" || echo "download failed: $url"
done
echo "f3c97391f7c4eaa677a78e090c7e97e6dc47b16f655f04683ebd37bef7fe0faa  $S/grub-2.12.tar.xz" | sha256sum -c -
rm -rf "$S/grub-2.12"
tar -C "$S" -xf "$S/grub-2.12.tar.xz"
cd "$S/grub-2.12"
# known gap in the 2.12 tarball
[ -f grub-core/extra_deps.lst ] || echo "depends bli part_gpt" > grub-core/extra_deps.lst
sed -i 's/for (i = 0; i < GRUB_NET_TRIES; i++)/for (i = 0; i < 10; i++) \/* BootBox: 10 instead of GRUB_NET_TRIES *\//' grub-core/net/arp.c
sed -i 's/#define TCP_SYN_RETRANSMISSION_COUNT GRUB_NET_TRIES/#define TCP_SYN_RETRANSMISSION_COUNT 10 \/* BootBox *\//' grub-core/net/tcp.c
# waiting for data (the box accepts but does not answer): 15 instead of 40 rounds, a little over 8 s instead of 31 s
sed -i 's/  while (try <= GRUB_NET_TRIES)/  while (try <= 15) \/* BootBox: 15 instead of GRUB_NET_TRIES *\//' grub-core/net/net.c
grep -n "BootBox" grub-core/net/arp.c grub-core/net/tcp.c grub-core/net/net.c
patch -p1 < "$R/grub/builder/patches/bootbox-ui.patch"
./configure --with-platform=efi --target=x86_64 --disable-werror --prefix=/opt/grub > /dev/null
make -j"$(nproc)" > /dev/null 2>&1 || { make 2>&1 | tail -30; exit 1; }
cd - > /dev/null
# theme into the memdisk
M=build/grub-memdisk
rm -rf "$M"
mkdir -p "$M/bootbox"
python3 grub/theme/theme.py "$M/bootbox"
for s in 18 22 30; do
    "$S/grub-2.12/grub-mkfont" -n WorkSans -s $s -r 0x20-0x7E,0xA0-0xFF -o "$M/bootbox/worksans-$s.pf2" \
        "$M/bootbox/worksans-regular.ttf"
    # file name stays (interface to the box's grub.cfg), the font inside is Work Sans SemiBold
    "$S/grub-2.12/grub-mkfont" -n WorkSansSemiBold -s $s -r 0x20-0x7E,0xA0-0xFF -o "$M/bootbox/worksans-halbfett-$s.pf2" \
        "$M/bootbox/worksans-semibold.ttf"
done
# mono font for the terminal and messages (loaded first, so it becomes the gfxterm font)
"$S/grub-2.12/grub-mkfont" -s 18 -r 0x20-0x7E,0xA0-0xFF,0x2190-0x2193,0x2500-0x257F -o "$M/bootbox/mono-18.pf2" \
    /usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf
rm "$M/bootbox"/*.ttf
(cd "$M" && tar --format=ustar --owner=0 --group=0 --sort=name --mtime=@0 -cf ../grub/memdisk.tar bootbox)
echo "memdisk: $(stat -c %s "$A/memdisk.tar") bytes"
MODS="part_gpt fat normal configfile echo test search search_fs_file search_label chain efinet net http
      linux serial terminal sleep reboot halt efi_gop all_video font regexp ls cat true
      memdisk tar png gfxterm gfxterm_background gfxmenu efifwsetup"
# -m sets the prefix to (memdisk)/boot/grub, hence -p after it: grub.cfg still comes from the ESP
"$S/grub-2.12/grub-mkimage" -d "$S/grub-2.12/grub-core" -O x86_64-efi -m "$A/memdisk.tar" -p /EFI/bootbox \
    -o "$A/BOOTX64.EFI" $MODS
rm "$A/memdisk.tar"
"$S/grub-2.12/grub-mkimage" --version
sha256sum "$A/BOOTX64.EFI" | tee "$A/BOOTX64.EFI.sha256"
