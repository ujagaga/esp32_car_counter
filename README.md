# ESP32 Car Counter

Counts cars entering and leaving a garage with a camera, shows the number of
free spaces on a web page, and colors a 10-LED WS2811 strip: green when more
than 2 spaces are free, orange at 2 or 1, red when full.

**Status:** camera preview, Wi-Fi setup, GitHub OTA, mDNS, free-space count
(set and corrected on the web page, saved across restarts) and the LED strip
work. Car detection is not implemented yet; it will be tuned with images from
the mounted camera.

## Hardware

- **Board:** ESP32-S3-WROOM-1 N16R8 camera board (16 MB flash, 8 MB octal
  PSRAM, CH343 USB-UART plus native USB, 24-pin DVP camera socket).
- **Camera:** OV5640 in the board's socket. Pin map in `car_counter/config.h`
  (Freenove / ESP32-S3-EYE layout).
- **LED strip:** 10 × WS2811 on GPIO 14. `LED_PIN`, `LED_COUNT`,
  `LED_BRIGHTNESS` and the default `LED_COLOR_*` values are in
  `car_counter/config.h`. Use a 74AHCT125 level shifter (or a first LED near the ESP) and a
  ~330 Ω series resistor on the data line; share ground through the cable.
- **Mounting (planned):** camera looks horizontally at the lane from about
  60 cm, at car roof height; cars cross the picture left to right when
  entering. The display is on a side wall at least 1 m away.

![Schematic](Schematic.png)

## Build environment

- [arduino-cli](https://arduino.github.io/arduino-cli/latest/installation/)
- ESP32 Arduino core (tested with 3.3.10): `arduino-cli core install esp32:esp32`
- Libraries: `arduino-cli lib install ArduinoJson "Adafruit NeoPixel"`

```sh
tools/build.sh                              # compile
PORT=/dev/ttyACM0 tools/build.sh upload     # compile and flash over USB
```

The board target is
`esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`
(two 3 MB OTA slots). Override with `FQBN=...` if needed. VS Code has Build and
Upload buttons (Quick Command Buttons extension); IntelliSense uses
`car_counter/.cache/compile_commands.json` from the last build.

## First setup

1. Flash once over USB through the CH343 port. The first flash must be over
   USB because it writes the OTA partition table; after that, updates arrive
   over Wi-Fi.
2. Join the Wi-Fi hotspot **CarCounter** (open) and open
   **http://192.168.4.1/**.
3. In the Wi-Fi section, enter your network name and password and save.
4. Open **http://carcounter.local/** from a device on the same network.
   mDNS does not cross subnets; if the name does not resolve, try
   `http://carcounter/` (DHCP hostname, depends on the router), or reserve an
   IP address in the router.

The setup hotspot stays on even when the device is connected to your network.
The serial log (115200 baud on the CH343 port) mirrors the log shown on the
page.

## Web pages

**Home** (`/`) shows only the number of free spaces, colored like the LED
strip, and a **Settings** button.

**Settings** (`/settings`):

- Free spaces with − / + buttons to correct the count, and **Number of
  spaces** with **Set and reset count** (sets the total and resets the free
  count to it). The default total is `DEFAULT_SPACES` in `config.h`; the
  values are saved and survive restarts and updates.
- LED colors for each state (more than 2 free, 2 or 1 free, full). Changes
  apply at once and are saved; the page also shows the values in `config.h`
  format so they can be copied in as new defaults.
- Live preview (MJPEG on port 81) and `/capture` for a single JPEG snapshot.
- Camera settings. Changes apply immediately; **Save camera settings** keeps
  them after restart.
- Wi-Fi settings, firmware version and **Check firmware** button.
- Device log (last 20 messages, cleared on reboot).

The page has no login; use it only on a trusted network.

## Firmware updates (OTA)

After every Wi-Fi connection, and when **Check firmware** is pressed, the
device:

1. Asks the GitHub API for the latest commit of `main` in
   `ujagaga/esp32_car_counter`.
2. Reads `car_counter/config.h` at that commit and parses `FIRMWARE_VERSION`.
3. If that number is higher than the running version, downloads
   `car_counter/build/car_counter.ino.bin` from the same commit, installs it
   in the inactive slot and restarts.

To release a new version:

1. Increase `FIRMWARE_VERSION` in `car_counter/config.h` (plain decimal
   integer, exactly one definition).
2. Run `tools/build.sh`.
3. Commit the source together with `car_counter/build/car_counter.ino.bin`
   and push to `main`.

Notes:

- The repository must stay public; the device downloads without a login. Do
  not put passwords or keys in the source or binary.
- HTTPS uses the core's certificate bundle and waits up to three minutes for
  network time. A failed check is retried up to three times, one minute apart.
- If an installed image does not report the version it was installed for, the
  device marks that version invalid and will not download it again. Publish a
  higher version or flash over USB to recover.

## Configuration

`car_counter/config.h` holds the firmware version, OTA repository settings,
hotspot name, mDNS hostname, camera pins, LED strip settings and the default
number of spaces. The default station Wi-Fi is
empty on purpose; set it on the web page. Saved Wi-Fi and camera settings live
in NVS and survive OTA updates, as do the number of spaces and the
free count (erasing flash removes them).

## Files

| Path | Purpose |
| --- | --- |
| `car_counter/car_counter.ino` | Setup and main loop |
| `car_counter/counter.*` | Free-space count, saved in NVS, and LED strip color |
| `car_counter/camera.*` | Camera init, capture and saved settings |
| `car_counter/wifi_connection.*` | Setup hotspot, station network, mDNS |
| `car_counter/http_client.*` | GitHub OTA |
| `car_counter/http_server.*` | Web pages and API (port 80), stream (port 81) |
| `car_counter/ui_home_html.h` | Home and settings pages |
| `car_counter/logger.*` | Log buffer shown on the page and on serial |
| `tools/build.sh` | Compile and flash |
