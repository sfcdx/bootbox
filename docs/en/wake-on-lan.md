<!-- SPDX-License-Identifier: CC-BY-SA-4.0 -->
# Wake-on-LAN

The box wakes the PC with a "magic packet" to its MAC address (UDP port 9, broadcast into the network). For this
to work from the powered-off state, the BIOS and the operating system have to cooperate. Without Wake-on-LAN the
boot choice still works: you switch the PC on with the button, GRUB asks the box.

## BIOS/UEFI

The names differ by manufacturer. You are looking for:

- **Wake on LAN** or "Power On By PCI-E", "Resume by LAN", "Wake Up by Onboard LAN": on.
- **ErP/EuP** (power saving mode when off): off. Otherwise the network card gets no power when off.
- **Deep Sleep** (Dell, Intel NUC): off.
- For GRUB also **Network Stack** on (see [hardware.md](hardware.md)).

To check: with the PC off, the LEDs on the network socket should keep glowing.

## Windows

1. **Fast startup off**: Control Panel, Power Options, "Choose what the power buttons do", untick "Turn on fast
   startup". With fast startup Windows does not shut down completely, and many network cards then do not wake
   up.
2. **Network card**: Device Manager, Network adapters, Properties:
   - "Power Management" tab: tick "Allow this device to wake the computer" and "Only allow a magic packet to wake
     the computer".
   - "Advanced" tab: "Wake on Magic Packet" on, "Energy Efficient Ethernet" and "Green Ethernet" off (if
     present). On Intel it is also called "Wake on Magic Packet from power off state".

## Linux

Check and enable it with `ethtool` (find the name of the network card with `ip link`):

    sudo ethtool enp3s0 | grep -i wake      # "Supports Wake-on: pumbg", "Wake-on: d" = off
    sudo ethtool -s enp3s0 wol g            # g = magic packet

This lasts until the next restart. To make it permanent:

- **NetworkManager** (most desktops, also Bazzite and Fedora):
  `nmcli connection modify "<connection>" 802-3-ethernet.wake-on-lan magic`
- **systemd-networkd**: set `WakeOnLan=magic` in a `.link` file under `/etc/systemd/network/`.

## Testing

From another computer on the network, PC off:

    wakeonlan aa:bb:cc:dd:ee:ff           # package wakeonlan, or through the box:
    curl -X POST -d '{"os":"windows","immediate":true}' http://<box>/api/start

Note: A Wake-on-LAN that does not come from the box uses up position 1 of the queue, because GRUB asks at
startup. If you need the PC for a specific system, wake it through the box (`/api/start` or the MCP tool `start`).
