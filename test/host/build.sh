#!/usr/bin/env bash
# Builds the firmware as a Linux program, with the emulator from the ESP8266 Arduino core (patch_core.py), the parts
# of the chip that it lacks (host.cpp) and stand-ins for the display and the WiFi portal (stubs/). Run "pio run" first:
# that downloads ArduinoJson and writes web_pages.h. Result: test/host/build/smartclock
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build="$here/build"
core="$build/core"
core_version=3.1.2 # The version in platform espressif8266 4.2.1

if [ ! -d "$core/.git" ] || [ ! -e "$core/.complete" ]; then
    rm -rf "$core"
    git -c advice.detachedHead=false clone -q --depth 1 -b "$core_version" https://github.com/esp8266/Arduino "$core"
    git -C "$core" submodule update -q --init --depth 1 \
        libraries/ESP8266SdFat libraries/LittleFS/lib/littlefs tools/sdk/ssl/bearssl
    touch "$core/.complete"
fi
# Patch again when patch_core.py has changed
if ! cmp -s "$here/patch_core.py" "$core/.patched"; then
    git -C "$core" checkout -q -- tests/host/common
    rm -rf "$core/tests/host/bin"
    python3 "$here/patch_core.py" "$core"
    cp "$here/patch_core.py" "$core/.patched"
fi

rm -f "$build/smartclock" # make would find it and conclude that there is nothing to do
cp "$here/smartclock.ino" "$build/smartclock.ino"
sources=$(find "$root/src" "$here/host.cpp" -name '*.cpp' | tr '\n' ' ')
make -C "$core/tests/host" -j"${JOBS:-4}" FORCE32=0 R=noexec \
    USERCXXSOURCES="$sources" \
    ULIBDIRS="$here/stubs:$root/.pio/libdeps/nodemcuv2/ArduinoJson:$root/src" \
    "$build/smartclock" > "$build/build.log" 2>&1 || { grep -E 'error|undefined' -A3 "$build/build.log" | head -60; exit 1; }
ln -sf "$core/tests/host/bin/$build/smartclock" "$build/smartclock"
echo "Built $build/smartclock"
