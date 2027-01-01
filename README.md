# M8 (m8c) for the TrimUI Brick Pro on Knulli

Version 1.1.3. m8c 2.2.3, built against Knulli `trimui-brick-pro-scarab-20261016` (kernel 4.9.191).
Works on a real Brick Pro, tried on one so far. Sleep is untested. Save your songs often, and please open an
issue with your `m8c-pro/log.txt`, whether it works or not.

This is an unofficial port, not affiliated with Dirtywave, TrimUI or Knulli. You need your own Teensy 4.1
running [M8 Headless](https://github.com/Dirtywave/M8HeadlessFirmware). If you enjoy it, consider
supporting Dirtywave by buying the real [M8](https://dirtywave.com).

## Read first: "Unknown error 255"

The Knulli build this port was made for, UzuCore's
[KNULLIK 20261016](https://github.com/UzuCore/KNULLIK/releases/tag/20261016) for the Brick Pro, has a bug that
closes **every game and port** with "Unknown error 255", including M8
([knulli-linux issue 142](https://github.com/knulli-cfw/knulli-linux/issues/142)). If your other games open
normally, skip this.

To fix it:

1. Open [`knullik-fix/boot-custom.sh`](knullik-fix/boot-custom.sh) and press **Download raw file**. Keep the name
   exactly `boot-custom.sh`.
2. Turn the Brick off and put its card in your computer.
3. Copy the file onto the small drive named **KNULLI**, next to `bootlogo.bmp`. Not inside a folder, and not on
   SHARE. If a `boot-custom.sh` is already there, keep a copy of it first.
4. Eject the card, put it back and start the Brick.

Tried on one Brick Pro so far. It runs at every start and
changes only the copy of the system in memory, so deleting the file and restarting undoes it. It does nothing on
other handhelds. The same file also:

- lets the Brick be found as `KNULLI.local` on your network
- lets USB drives open
- stops a new card from starting with Korean language, time zone, keyboard and Wi-Fi region (saved settings stay)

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

- **"Unknown error 255":** see [Read first](#read-first-unknown-error-255).
- **Crackling:** set `AUDIO_BUFFER=1024`. **Too much delay:** try `256`.
- **"M8 device not detected":** use the **top** USB-C port and a cable that carries data. The port talks
  to the M8 directly over USB and needs no driver.
- **No sound:** press Volume Up several times first (each press is 5 %). Still nothing: quit, unplug the Teensy, plug it back in, and start M8 again.
- **Anything else:** `m8c-pro/log.txt` records the screen, controls, sound and driver of the last run.

## Remove

Delete `M8.sh` and `m8c-pro`. No system files are changed; the sleep helper and USB driver are
loaded into memory and disappear on reboot. If you added the Error 255 fix, delete `boot-custom.sh` from the
KNULLI drive too, but games will stop opening again if your Knulli still has the bug.

## Credits

- [m8c](https://github.com/laamaa/m8c) by Jonne Kokkonen (MIT)
- Framebuffer and audio-pump approach, `libSDL3.so.0` and packaging of the driver:
  [myldy20/m8c-trimui-brick-knulli](https://github.com/myldy20/m8c-trimui-brick-knulli) (MIT)
- `cdc-acm.ko`: Linux 4.9.191 (GPL-2.0), unmodified binary; kernel source at
  [kernel.org](https://cdn.kernel.org/pub/linux/kernel/v4.x/linux-4.9.191.tar.xz). Taken from
  [f32-0/m8c-brick-knulli](https://github.com/f32-0/m8c-brick-knulli)
- Direct USB connection without a kernel driver: idea and first working Brick build by wardgco, in
  [Aalenberg/m8c-trimui-brick-pro-nextui issue 1](https://github.com/Aalenberg/m8c-trimui-brick-pro-nextui/issues/1)
- Wake-from-sleep audio clock fix: [mauSuaza/m8c-trimui-brick-pro](https://github.com/mauSuaza/m8c-trimui-brick-pro) (MIT)
- Error 255 fix: based on UzuCore's own later correction to KNULLIK, and the reports in knulli-linux issues
  142, 69 and 144
- SDL3 (zlib), libserialport 0.1.1 (LGPL-3.0+), and Knulli's own libusb (LGPL-2.1+, not included). Source and build script for this port are in `source/`.

M8 and its firmware belong to Dirtywave and are not included. Dirtywave does not permit selling
products or services that include the firmware.
