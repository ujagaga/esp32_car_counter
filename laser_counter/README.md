# ESP32-C3 Mini Laser Car Counter

Counts cars entering and leaving a garage using **two TOF400 (VL53L1X) laser distance sensors** placed **2 m apart** across the lane on an **ESP32-C3 Mini**.

Because a car is longer than 2 m, it reduces the measured distance on **both** sensors simultaneously, while a pedestrian (~0.5 m wide) only triggers one sensor at a time and is ignored.

## Hardware & Wiring

* **MCU:** ESP32-C3 Mini (`esp32:esp32:esp32c3`, 4 MB flash)
* **Sensors:** 2 × TOF400C (VL53L1X I²C breakout, 4 m max range, 3.3 V)
* **LED strip (optional):** 10 × WS2811 on `GPIO 3`

Default pin map in `laser_counter/config.h` (chosen to avoid ESP32-C3 strapping pins `2, 8, 9`, LOLIN C3 Mini onboard RGB LED `7`, USB `18–19`, and UART0 `20–21`):

| Signal | ESP32-C3 Pin | Notes |
| --- | --- | --- |
| I²C `SDA` | `GPIO 4` | Shared bus to both TOF400 sensors |
| I²C `SCL` | `GPIO 5` | Shared bus to both TOF400 sensors |
| Sensor A `XSHUT` | `GPIO 0` | Assigned I²C address `0x30` at boot |
| Sensor B `XSHUT` | `GPIO 1` | Assigned I²C address `0x31` at boot |
| WS2811 `DIN` | `GPIO 3` | Status LED strip (330 Ω series resistor) |
| Power | `3.3V` / `GND` | Shared ground to sensors and LED strip |

> **Note:** Both TOF400C sensors power up at default I²C address `0x29`. At boot the firmware holds both `XSHUT` pins low, brings Sensor A up and assigns `0x30`, then brings Sensor B up and assigns `0x31`. The I²C bus runs at **50 kHz** to tolerate longer sensor cables (~1–2 m); use external 2.2 kΩ pull-ups to `3.3V` and pair `SDA`/`GND` and `SCL`/`3.3V` (avoid twisting `SDA` and `SCL` together).

## Detection Logic

1. Each sensor polls continuously in VL53L1X Long mode (up to 4 m, 33 ms timing budget).
2. A sensor becomes **occupied** when a valid distance reading falls within `min_dist_mm .. threshold_mm` (default `50 .. 2200` mm), and clears when readings exceed `threshold_mm + hysteresis_mm` (or go out of range) for `clear_ms` (`150` ms).
3. A crossing counts only when:
   * Both sensors are occupied simultaneously for at least `min_overlap_ms` (`80` ms) — **rejects pedestrians**.
   * The entry sensor differs from the final exit sensor (`A → B` vs `B → A`) — **rejects cars that reverse out**.
4. `A → B` decrements free spaces (`-1`, entering), `B → A` increments (`+1`, leaving). Toggle **Direction** (`invert = 1`) on `/settings` or the website `/device?id=laser` page if mounted in reverse.

## Build & Upload

Required libraries (`arduino-cli`):

```sh
arduino-cli core install esp32:esp32
arduino-cli lib install ArduinoJson "Adafruit NeoPixel" VL53L1X
```

Compile and flash:

```sh
tools/build.sh laser_counter
PORT=/dev/ttyACM0 tools/build.sh laser_counter upload
```

Board target: `esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio,PartitionScheme=no_fs` (two 2 MiB OTA slots on 4 MB flash).

## Web UI & Cloud Integration

* **Setup AP:** `LaserCounter` (open, `http://192.168.4.1/`)
* **mDNS:** `http://lasercounter.local/`
* **Settings (`/settings`):** Live distance readout for Sensor A & Sensor B, gate state, detection tunables, free-space count & LED colors, Wi-Fi, GitHub OTA (`laser_counter/build/laser_counter.ino.bin`), and website upload.
* **Website identification:** Uploads include `"device": "laser"` in `POST /api/count` so the web service distinguishes it from the ESP32-S3 camera module.
