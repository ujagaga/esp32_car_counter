#!/usr/bin/env bash
#
# Build (and optionally flash) car_counter or laser_counter firmware.
#
#   tools/build.sh                         compile car_counter (ESP32-S3)
#   tools/build.sh upload                  compile and flash car_counter over USB
#   tools/build.sh laser_counter           compile laser_counter (ESP32-C5)
#   tools/build.sh laser_counter upload    compile and flash laser_counter over USB
#
# Overrides via env:
#   TARGET=car_counter|laser_counter       select sketch directory
#   FQBN=...                               override full board target and flash options
#   PORT=/dev/ttyACM0                      serial port for upload
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TARGET="${TARGET:-car_counter}"
ACTION=""
for arg in "$@"; do
  case "$arg" in
    car_counter|laser_counter) TARGET="$arg" ;;
    upload) ACTION="upload" ;;
    *) echo "Unknown argument: $arg" >&2; exit 2 ;;
  esac
done

SKETCH_DIR="$REPO_DIR/$TARGET"
if [ "$TARGET" = "laser_counter" ]; then
  # ESP32-C3 Mini (4 MB flash, two 2 MiB OTA slots, USB CDC enabled, DIO flash).
  DEFAULT_FQBN="esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio,PartitionScheme=no_fs"
else
  # ESP32-S3 N16R8: 16 MB flash, two 3 MiB OTA slots, 8 MB octal PSRAM.
  DEFAULT_FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi"
fi
FQBN="${FQBN:-$DEFAULT_FQBN}"
PORT="${PORT:-/dev/ttyACM0}"

command -v arduino-cli >/dev/null 2>&1 || {
  echo "arduino-cli not found on PATH. Install: https://arduino.github.io/arduino-cli/latest/installation/" >&2
  exit 1
}

arduino-cli compile --fqbn "$FQBN" --output-dir "$SKETCH_DIR/build" --build-path "$SKETCH_DIR/.cache" "$SKETCH_DIR"

if [ "$ACTION" = "upload" ]; then
  arduino-cli upload --fqbn "$FQBN" -p "$PORT" --input-dir "$SKETCH_DIR/build" "$SKETCH_DIR"
fi
