#!/usr/bin/env bash
# Builds one .bin file per line of tools/variants.txt with arduino-cli.
# Each .bin holds everything (bootloader, partitions, program) and is flashed at address 0x0.
#   tools/build_firmware.sh            build all
#   PATCH_ONLY=1 tools/build_firmware.sh   only write the changed sketch copies (for checking)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$ROOT/build/src"; OUT="$ROOT/build/firmware"
rm -rf "$ROOT/build"; mkdir -p "$WORK" "$OUT"

fqbn() {
  case "$1" in
    esp32)   echo "esp32:esp32:esp32" ;;
    esp8285) echo "esp8266:esp8266:espmxdevkit" ;;
    *) echo "unknown chip $1" >&2; exit 1 ;;
  esac
}

# replace exactly one line, or stop with an error
replace() {   # file old new
  local n; n=$(grep -c -x -F -- "$2" "$1" || true)
  [ "$n" = 1 ] || { echo "$1: expected one line '$2', found $n" >&2; exit 1; }
  OLD="$2" NEW="$3" perl -i -pe 'if ($_ eq "$ENV{OLD}\n" || $_ eq "$ENV{OLD}\r\n") { s/\Q$ENV{OLD}\E/$ENV{NEW}/ }' "$1"
}

grep -v '^\s*#' "$ROOT/tools/variants.txt" | grep -v '^\s*$' | while IFS='|' read -r name sketch chip opts; do
  name=$(echo $name); sketch=$(echo $sketch); chip=$(echo $chip); opts=$(echo $opts | tr -d ' ')
  src="$WORK/$name/$sketch"; mkdir -p "$src"; cp "$ROOT/$sketch/"* "$src/"
  ino="$src/$sketch.ino"
  lines=""
  for o in ${opts//,/ }; do
    case "$o" in
      button0)  lines+="#define PIN_BUTTON 0"$'\n' ;;
      led2)     lines+="#define PIN_LED 2"$'\n'"#define LED_ON HIGH"$'\n' ;;
      rfmodule) replace "$ino" "#define RF_MODULE_BOARD  0" "#define RF_MODULE_BOARD  1" ;;
      servos8)  replace "$ino" "#define ESP_M_SERVOS  6" "#define ESP_M_SERVOS  8" ;;
      *) echo "$name: unknown setting $o" >&2; exit 1 ;;
    esac
  done
  if [ -n "$lines" ]; then     # board lines go just above the first #include "junkyard...
    inc=$(grep -n -m1 '^#include "junkyard' "$ino" | cut -d: -f1)
    [ -n "$inc" ] || { echo "$ino: no #include line" >&2; exit 1; }
    LINES="$lines" perl -i -pe 'print $ENV{LINES} if $. == '"$inc" "$ino"
  fi
  [ "${PATCH_ONLY:-0}" = 1 ] && { echo "patched $name"; continue; }
  echo "=== $name"
  arduino-cli compile --fqbn "$(fqbn "$chip")" --output-dir "$src/out" "$src"
  if [ -f "$src/out/$sketch.ino.merged.bin" ]; then
    cp "$src/out/$sketch.ino.merged.bin" "$OUT/$name.bin"
  else
    cp "$src/out/$sketch.ino.bin" "$OUT/$name.bin"     # ESP8266: the normal .bin already starts at 0x0
  fi
done
[ "${PATCH_ONLY:-0}" = 1 ] || { ls -l "$OUT"; (cd "$OUT" && sha256sum *.bin > SHA256SUMS.txt); }
