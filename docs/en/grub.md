<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Set up GRUB

## Principle

A GRUB of its own sits first in the UEFI boot order. It gets an address by DHCP, requests
`http://<box>/boot.cfg`, receives the chosen system and starts that system's own bootloader (Windows Boot
Manager, shim of Fedora or Ubuntu, systemd-boot, Limine). The existing bootloaders of the systems stay as they are.

    UEFI -> BootBox-GRUB -> asks the box -> Windows Boot Manager | shim/GRUB of the distribution | systemd-boot | Limine

## What it looks like

With the BootBox GRUB and the `grub.cfg` of your box:

- **The box has chosen (normal case):** only the BootBox logo on black, no text, then the chosen system starts.
  After the box answers, GRUB waits one more second under the logo for a key (`grub_timeout_s`, 0 to 30,
  0 = immediately).
- **Key pressed:** Hold any key (space, Shift, an arrow) as soon as the logo appears. The menu then comes without a
  countdown, with the box's system preselected. Left and right arrows choose, Enter starts.
- **The box does not answer** (off, Wi-Fi gone, hanging): after 5 to 10 seconds the menu appears with a notice, after
  5 seconds the default system starts.

![Splash](../images/grub-splash.png)
![Menu without an answer from the box](../images/grub-no-answer-en.png)
![Menu after a key press](../images/grub-menu-en.png)

Each system gets its logo as on the box; systems with their own logo or none get a tile with their first letter.
"UEFI" opens the firmware settings. The language follows the box. The theme is built into
`bootbox-grub-x64.efi`; with another GRUB you get the plain text menu.

## What you need

- `bootbox-grub-x64.efi` from the release: GRUB 2.12 with a shortened network retry schedule (5 instead of 32
  seconds of waiting without the box) and a built-in theme (splash, menu with system tiles), see `grub/builder/`
  and `grub/theme/`. You can build it yourself with `bash tools/build.sh grub` (result `build/grub/BOOTX64.EFI`). A
  normal GRUB from the distribution also works (see below).
- `grub.cfg` from your box: web interface, "PC and GRUB", "Download grub.cfg" (or `http://<box>/grub.cfg?pc=0`).
  It contains the address of the box, one menu entry per system with its boot file, and the default system.
- The EFI system partition (ESP) of the PC. If the PC has several drives, take the ESP of the drive the PC
  boots from.

## Step by step (from Linux)

Find the ESP and check which boot files exist:

    findmnt /boot/efi || findmnt /efi || findmnt /boot     # where the ESP is mounted
    sudo find /boot/efi/EFI -iname '*.efi'                 # paths of the boot files

The boot files in the `grub.cfg` must match these paths (the templates know the usual ones; change them in
the web interface under "Systems", field "Boot file", then download the `grub.cfg` again). GRUB searches every
boot file on all partitions, so it does not have to be on the same ESP.

Copy BootBox-GRUB and `grub.cfg` (GRUB looks for its `grub.cfg` in the same folder `/EFI/bootbox`):

    sudo mkdir -p /boot/efi/EFI/bootbox
    sudo cp bootbox-grub-x64.efi /boot/efi/EFI/bootbox/BOOTX64.EFI
    sudo cp grub.cfg /boot/efi/EFI/bootbox/grub.cfg

Create the UEFI entry and move it to the front (adjust drive and partition number of the ESP, `lsblk` helps):

    sudo efibootmgr -c -d /dev/nvme0n1 -p 1 -L BootBox -l '\EFI\bootbox\BOOTX64.EFI'
    sudo efibootmgr                                  # read the new number, e.g. Boot0007
    sudo efibootmgr -o 0007,0000,0001                # BootBox first, the rest as before

Installers and updates of some systems move themselves to the front again. In that case repeat `efibootmgr -o` or
check the order in the UEFI menu.

## From Windows

In a command prompt as administrator:

    mountvol S: /S
    mkdir S:\EFI\bootbox
    copy bootbox-grub-x64.efi S:\EFI\bootbox\BOOTX64.EFI
    copy grub.cfg S:\EFI\bootbox\grub.cfg
    bcdedit /copy {bootmgr} /d "BootBox"
    bcdedit /set {<new-id>} path \EFI\bootbox\BOOTX64.EFI
    bcdedit /set {fwbootmgr} displayorder {<new-id>} /addfirst
    mountvol S: /D

`{<new-id>}` is the ID that the `bcdedit /copy` command prints.

## Windows and one Linux

The usual case. Systems in the box: Windows (`/EFI/Microsoft/Boot/bootmgfw.efi`) and e.g. Ubuntu
(`/EFI/ubuntu/shimx64.efi`). Ubuntu's GRUB stays and starts after the BootBox as usual; you can shorten its own
menu with `GRUB_TIMEOUT=0` in `/etc/default/grub`.

## Several Linux systems with their own bootloader

Each system gets its own entry in the box with its boot file, e.g. Fedora
`/EFI/fedora/shimx64.efi`, Arch with systemd-boot `/EFI/systemd/systemd-bootx64.efi`, Omarchy
`/EFI/limine/limine_x64.efi`. If two systems share the same path (two distributions with systemd-boot on
different ESPs), `search --file` always finds the first one. In that case, in the downloaded `grub.cfg`, replace
the search in the second entry with one by the ID of the partition:

    sudo blkid /dev/nvme1n1p1                         # UUID of the second ESP, e.g. 1A2B-3C4D
    # in grub.cfg instead of "search --no-floppy --file --set=root ...":
    search --no-floppy --fs-uuid --set=root 1A2B-3C4D

If you later download the `grub.cfg` from the box again, you have to make this change again.

## Secure Boot

The BootBox GRUB is not signed. **Easiest way: Secure Boot off in the UEFI.** Some games with anti-cheat
require Secure Boot under Windows; in that case use the second way:

**With your own key via shim (MOK):** The shim of a distribution is signed by Microsoft and loads a GRUB that is
signed with a key you enroll yourself.

    openssl req -new -x509 -newkey rsa:2048 -nodes -days 3650 -subj "/CN=BootBox/" \
        -keyout mok.key -out mok.crt
    openssl x509 -in mok.crt -outform DER -out mok.cer
    sbsign --key mok.key --cert mok.crt --output grubx64.efi bootbox-grub-x64.efi
    sudo mokutil --import mok.cer                      # remember the password, enter it in MokManager on restart
    sudo cp /boot/efi/EFI/<distribution>/shimx64.efi /boot/efi/EFI/<distribution>/mmx64.efi /boot/efi/EFI/bootbox/
    sudo cp grubx64.efi /boot/efi/EFI/bootbox/grubx64.efi

The UEFI entry then points to `\EFI\bootbox\shimx64.efi`. Every boot file that GRUB loads afterwards must also
be signed: Windows and the shims of the distributions are, systemd-boot and Limine usually are not. We did not
reproduce this way in the test VM; it follows the usual procedure of shim and MOK.

## Without the BootBox GRUB build

A GRUB from the distribution also works, but without the box it waits about 32 seconds and shows the text menu
with the "BootBox: ..." lines instead of the splash and tiles:

    grub-mkimage -O x86_64-efi -p /EFI/bootbox -o BOOTX64.EFI part_gpt fat normal configfile echo test \
        search search_fs_file chain efinet net http sleep reboot halt efi_gop all_video font regexp true

## Fallback and troubleshooting

- **Box off or Wi-Fi gone:** GRUB shows the menu with "The BootBox is not answering" and after 5 seconds starts
  the default system that was set when the `grub.cfg` was downloaded.
- **"The BootBox is not answering" although the box is running:** Network stack in the UEFI on? Cable in the same network? Does the box still have
  the address from the `grub.cfg` (DHCP reservation)? In the GRUB menu press `c`, then `net_bootp` and `net_ls_addr`
  show whether GRUB gets an address.
- **System does not start:** Wrong boot file, GRUB reports "Boot file not found: ..." and then shows the menu. In
  the GRUB menu `c`, then `ls (hd0,gpt1)/EFI/` and look at the
  subfolders, correct the path in the web interface, download the `grub.cfg` again.
- **Troubleshooting without the splash:** The status lines starting with "BootBox:" (asking the box, its choice, no
  answer) still go to every output except the screen (for example the serial console). In the menu, `c` opens the command line as usual.
- **The box shows the wrong PC:** several PCs, but MAC not entered. Set the MAC in the web interface, or
  "Learn" and start the PC once.
