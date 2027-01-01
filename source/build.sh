#!/bin/bash
# Cross-compile m8c for the Brick Pro. Needs: zig, SDL3 3.2.20 source (headers), an arm64
# libSDL3.so.0 (3.2.20), libserialport 0.1.1 source, m8c v2.2.3 source.
# Also libusb-1.0: a folder with libusb.h, and Knulli's own arm64 libusb-1.0.so.0 (used from the system, not bundled).
# usage: build.sh ZIG SDL_SRC LIBSDL3_SO SERIALPORT_SRC M8C_SRC WORKDIR OUTPUT USB_HEADER_DIR LIBUSB_SO OUTPUT_DIRECT
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ZIG=$1 SDL=$2 SO=$3 SP=$4 M8C=$5 W=$6 OUT=$7 UH=$8 US=$9 OUT2=${10}
W="$(mktemp -d "$W/build.XXXXXX")"; mkdir -p "$W/build/lib" # always a fresh folder, nothing deleted
cp -R "$M8C" "$W/build/m8c"; cp "$SO" "$W/build/lib/libSDL3.so"
python3 "$HERE/port/patch_m8c.py" "$W/build/m8c"
export ZIG_GLOBAL_CACHE_DIR="$6/zig-cache" ZIG_LOCAL_CACHE_DIR="$6/zig-cache"
CC=("$ZIG" cc -target aarch64-linux-gnu.2.31 -mcpu=cortex_a53 -O2 -DNDEBUG)
cp -R "$SP" "$W/build/sp"
(cd "$W/build/sp" && ./configure --host=aarch64-linux-gnu --disable-shared CC="${CC[*]}" AR="$ZIG ar" \
  RANLIB="$ZIG ranlib" >configure.log 2>&1 && make >make.log 2>&1) || { tail -30 "$W"/build/sp/*.log; exit 1; }
cd "$W/build"
"${CC[@]}" -std=gnu11 -D_GNU_SOURCE -DUSE_LIBSERIALPORT -Wall -Wextra -Wno-unused-parameter \
  -I"$SDL/include" -Isp $(find m8c/src -name '*.c') \
  sp/.libs/libserialport.a \
  -Llib -lSDL3 -lm -lpthread -Wl,-rpath,'$ORIGIN/lib' -s -o "$OUT"
# Second program: direct USB, for when no serial port appears. Sound still comes through the kernel.
cp "$US" lib/libusb-1.0.so
"${CC[@]}" -std=gnu11 -D_GNU_SOURCE -DUSE_LIBUSB -Wall -Wextra -Wno-unused-parameter \
  -I"$SDL/include" -I"$UH" $(find m8c/src -name '*.c') \
  -Llib -lSDL3 -lusb-1.0 -lm -lpthread -Wl,--allow-shlib-undefined -Wl,-rpath,'$ORIGIN/../lib' -s -o "$OUT2"
