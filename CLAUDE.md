# Notes for continuing work

See README.md for setup, build and OTA. This file records decisions and the
plan for the unfinished parts.

## Status (2026-11-28)

Firmware v2 runs on the device: camera preview, Wi-Fi setup hotspot, GitHub
OTA and mDNS (`carcounter.local`) are verified on hardware. OTA was tested end
to end (v1 → v2 from GitHub). Car detection and the WS2812 digit are not
started; they wait for snapshots/clips from the mounted camera.

## Decisions

- **Board:** ESP32-S3 N16R8 camera board (CH343 + native USB, DVP socket).
  Rejected: ESP32-S3 Super Mini (S3FH4R2, 2 MB PSRAM; camera would need ~16
  hand-wired pins) and AI-Thinker ESP32-CAM (classic ESP32, no USB, weak
  antenna, no headroom for ML).
- **Camera:** OV5640, Freenove / ESP32-S3-EYE pin map (confirmed working).
- **Framework:** Arduino (arduino-cli), not ESP-IDF. Ported from the user's
  MiniBot ESP32_CAM sketch; S3 UART link, console, sleep and voice gateway
  were removed.
- **Updates:** OTA from this public repo; USB is only for the first flash.
- **No secrets in source:** repo and binaries are public. Default station
  Wi-Fi is empty; it is set on the web page.

## Installation geometry

- Camera looks horizontally at the lane from about 60 cm, at car roof height.
  A passing car fills the whole frame.
- Entering cars move left → right in the picture (free spaces −1); leaving
  cars move right → left (+1). Count starts at 9, clamped to 0..9.
- Display: DIY WS2812B 7-segment digit on a side wall, at least 1 m away, at
  90° to the camera, likely above it. One data GPIO over a cable carrying
  5 V, GND and data.
- Some fixed lighting; headlights add light but are not aimed at the camera.

## Detection plan (agreed, not implemented)

- Frame differencing on small grayscale frames.
- People must not be counted. At 60 cm both a car and a person fill most of
  the frame, so a size filter does not work. Instead estimate object length:
  leading-edge speed across the frame × time the frame stays covered. A car is
  about 4–5 m, a person under 1 m.
- Count only full traversals (enter at one edge, leave at the other);
  direction comes from the leading edge.
- Thresholds and detection zone adjustable on the web page, with a debug
  outline drawn on the preview.
- − / + buttons on the web page to correct the count.
- Use a short exposure to limit motion blur.
- Only if the simple filters fail: small on-device model (esp-dl).

## Open questions for the user

- LED data GPIO (any free GPIO; the user decides when building the digit).
- LEDs per segment and segment chain order.
- Snapshots or clips of cars and people passing, in daylight and at night,
  from the mounted camera.

## Release procedure

Bump `FIRMWARE_VERSION` in `car_counter/config.h`, run `tools/build.sh`, commit
source plus `car_counter/build/car_counter.ino.bin`, push to `main`. The device
updates itself on its next Wi-Fi connection or via **Check firmware**. Ask the
user before pushing.
