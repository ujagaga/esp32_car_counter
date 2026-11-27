#!/usr/bin/env bash
#
# Build (and optionally flash) the car counter firmware.
#
#   tools/build.sh            compile only
#   tools/build.sh upload     compile, then flash over USB
#
# Overrides via env:
#   FQBN=...                  override full board target and flash options
#   PORT=/dev/ttyACM0         serial port for upload
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SKETCH_DIR="$REPO_DIR/car_counter"
# ESP32-S3 N16R8: 16 MB flash, two 3 MiB OTA slots, 8 MB octal PSRAM.
FQBN="${FQBN:-esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi}"
PORT="${PORT:-/dev/ttyACM0}"

command -v arduino-cli >/dev/null 2>&1 || {
  echo "arduino-cli not found on PATH. Install: https://arduino.github.io/arduino-cli/latest/installation/" >&2
  exit 1
}

arduino-cli compile --fqbn "$FQBN" --output-dir "$SKETCH_DIR/build" --build-path "$SKETCH_DIR/.cache" "$SKETCH_DIR"

if [ "${1:-}" = "upload" ]; then
  arduino-cli upload --fqbn "$FQBN" -p "$PORT" --input-dir "$SKETCH_DIR/build" "$SKETCH_DIR"
fi
