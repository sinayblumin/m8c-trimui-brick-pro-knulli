# M8 (m8c) for the TrimUI Brick Pro on Knulli

Version 1.0.0. m8c 2.2.3, built against Knulli `trimui-brick-pro-scarab-20261016` (kernel 4.9.191).
**Test version: not yet tried on a real Brick Pro.** Its logic and launcher tests pass on a computer,
but display, sound, delay and sleep still need confirming on the device. Save your songs often, and
please open an issue with your `m8c-pro/log.txt`, whether it works or not.

This is an unofficial port, not affiliated with Dirtywave, TrimUI or Knulli. You need your own Teensy 4.1
running [M8 Headless](https://github.com/Dirtywave/M8HeadlessFirmware). If you enjoy it, consider
supporting Dirtywave by buying the real [M8](https://dirtywave.com).

## Install

1. Download the zip from Releases and unzip it. Copy what is inside `roms/ports/` (the file `M8.sh` and the folder `m8c-pro`) into
   `roms/ports/` on the Brick's SHARE storage. From a Mac on the same Wi-Fi: Finder > Go >
   Connect to Server > `smb://<the Brick's IP address>/share`.
2. On the Brick: Start > Game Settings > Update Gamelists.
3. Plug the Teensy into the **top** USB-C port, then open Ports > M8.

## Controls

| Brick Pro | M8 |
|---|---|
| D-pad, left stick | Arrows |
| Right stick | Shift + arrows (change screen) |
| A | Edit |
| B | Option |
| X | Option + Edit |
| L1, L2, Select | Shift |
| R1, R2, Start | Play |
| R3 (click right stick) | Switch crisp / full picture |
| L3 (click left stick) | Redraw the screen |
| **Menu + Start** | Quit |
| L3 + R3 held 2 seconds | Quit (backup) |

Change any of these in `m8c-pro/settings.conf`, along with sound delay, picture and sleep.

## If something is wrong

- **Crackling:** set `AUDIO_BUFFER=1024`. **Too much delay:** try `256`.
- **Rotating cube instead of the M8:** the Teensy is not detected. Check the port and the cable.
- **Anything else:** `m8c-pro/log.txt` records the screen, controls, sound and driver of the last run.

## Remove

Delete `M8.sh` and `m8c-pro`. No system files are changed; the sleep helper and USB driver are
loaded into memory and disappear on reboot.

## Credits

- [m8c](https://github.com/laamaa/m8c) by Jonne Kokkonen (MIT)
- Framebuffer and audio-pump approach, `libSDL3.so.0` and packaging of the driver:
  [myldy20/m8c-trimui-brick-knulli](https://github.com/myldy20/m8c-trimui-brick-knulli) (MIT)
- `cdc-acm.ko`: Linux 4.9.191 (GPL-2.0), unmodified binary; kernel source at
  [kernel.org](https://cdn.kernel.org/pub/linux/kernel/v4.x/linux-4.9.191.tar.xz). Taken from
  [f32-0/m8c-brick-knulli](https://github.com/f32-0/m8c-brick-knulli)
- Wake-from-sleep audio clock fix: [mauSuaza/m8c-trimui-brick-pro](https://github.com/mauSuaza/m8c-trimui-brick-pro) (MIT)
- SDL3 (zlib), libserialport 0.1.1 (LGPL-3.0+). Source and build script for this port are in `source/`.

M8 and its firmware belong to Dirtywave and are not included. Dirtywave does not permit selling
products or services that include the firmware.
