# Notes for continuing work

See README.md for setup, build and OTA. This file records decisions and the
plan for the unfinished parts.

## Status (2026-11-28)

Firmware v3 (built and USB-flashed, tested via the API): camera preview,
Wi-Fi setup hotspot, GitHub OTA and mDNS (`carcounter.local`) are verified on
hardware; OTA was tested end to end (v1 → v2 from GitHub). Free-space count
with − / + and configurable total (NVS-persisted, verified across reboot), and
a 10-LED strip colored by count (not yet tested with real LEDs). Home page `/`
shows only the count; everything else is on `/settings`. Car detection is not
started; it waits for snapshots/clips from the mounted camera.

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
  cars move right → left (+1). Count is clamped to 0..total spaces (total set
  on the settings page, default `DEFAULT_SPACES` = 9).
- Display: one strip of 10 WS2812B LEDs on a side wall, at least 1 m away,
  likely above the camera. Whole strip one color: green when free > 2, orange
  at 2 or 1, red at 0 (the 7-segment digit was dropped). Data on GPIO 14 by
  default (`LED_PIN`); colors and brightness in `config.h`. Over a cable carrying 5 V, GND and data.
- Some fixed lighting; headlights add light but are not aimed at the camera.

## Detection plan (agreed, not implemented)

- Frame differencing on small grayscale frames.
- People must not be counted. At 60 cm both a car and a person fill most of
  the frame, so a size filter does not work. Instead estimate object length:
  leading-edge speed across the frame × time the frame stays covered. A car is
  about 4–5 m, a person under 1 m.
- Count only full traversals (enter at one edge, leave at the other);
  direction comes from the leading edge.
- Thresholds and detection zone adjustable on the settings page, with a
  debug outline drawn on the preview.
- Detection calls `COUNTER_adjust(-1)` on entry and `COUNTER_adjust(+1)` on
  exit (`counter.h`); − / + buttons already exist.
- Use a short exposure to limit motion blur.
- Only if the simple filters fail: small on-device model (esp-dl).

## Open questions for the user

- Final LED data GPIO if not 14 (free on this board: 1, 2, 14, 21, 38–42, 47).
- Snapshots or clips of cars and people passing, in daylight and at night,
  from the mounted camera.

## Release procedure

Bump `FIRMWARE_VERSION` in `car_counter/config.h`, run `tools/build.sh`, commit
source plus `car_counter/build/car_counter.ino.bin`, push to `main`. The device
updates itself on its next Wi-Fi connection or via **Check firmware**. Ask the
user before pushing.
