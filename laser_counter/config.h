#pragma once
#define FIRMWARE_VERSION 1
#define DEVICE_TYPE "laser"

#define OTA_GITHUB_REPOSITORY "ujagaga/esp32_car_counter"
#define OTA_GITHUB_BRANCH "main"
#define OTA_FIRMWARE_DIRECTORY "laser_counter"
#define OTA_FIRMWARE_BINARY "laser_counter.ino.bin"
#define OTA_CHECK_INTERVAL_MS 600000  // also check GitHub every 10 min while connected

// Setup AP remains available even when joining another network fails.
#define WIFI_AP_SSID "LaserCounter"
#define WIFI_AP_PASSWORD ""
// "Station only" mode starts the setup AP after this long without a connection.
#define WIFI_AP_FALLBACK_MS 300000
// mDNS / DHCP name: the UI is reachable at http://<name>.local/
#define HOSTNAME "lasercounter"
// Empty: set the station network on the setup page. The repo and binaries are public.
#define WIFI_DEFAULT_SSID ""
#define WIFI_DEFAULT_PASSWORD ""

// ESP32-C3 Mini pins (avoiding strapping pins 2, 8, 9, LOLIN RGB LED 7, USB 18-19, and UART0 20-21).
#define I2C_SDA_PIN     4
#define I2C_SCL_PIN     5
#define TOF_A_XSHUT_PIN 0
#define TOF_B_XSHUT_PIN 1
#define TOF_A_ADDR      0x30
#define TOF_B_ADDR      0x31

// WS2811 status strip: whole strip green (>2 free), orange (1-2), red (0).
#define LED_PIN          3
#define LED_COUNT        10
#define LED_BRIGHTNESS   64   // 0-255, scales all colors
#define LED_COLOR_GREEN  0x00FF00
#define LED_COLOR_ORANGE 0xFF5000
#define LED_COLOR_RED    0xFF0000

// Free spaces used until a different number is saved on the web page.
#define DEFAULT_SPACES 9

// Website upload of the free count. The token is set on the settings page (repo is public).
#define UPLOAD_DEFAULT_URL  "https://parking.radinaradionica.com/api/count"
#define UPLOAD_INTERVAL_MS  180000  // upload even without a change, so the website sees the device is online
#define UPLOAD_RETRY_MS     30000   // retry delay after a failed upload

// Wi-Fi/upload settings changed on the website are undone unless an upload works within this time.
#define REMOTE_TRIAL_MS 600000

// Laser gate defaults (two TOF400 / VL53L1X sensors placed 2 m apart across the lane).
// Values set on the device or website are saved in NVS and win.
#define LASER_THRESHOLD_MM   2200   // distance (mm) below which an object triggers the sensor
#define LASER_MIN_DIST_MM    50     // ignore closer readings (lens droplets / insects)
#define LASER_HYSTERESIS_MM  150    // reading must rise above threshold + hysteresis to release
#define LASER_MIN_OVERLAP_MS 80     // both sensors must be occupied together this long to count as a car
#define LASER_CLEAR_MS       150    // clear hold time before releasing (bridges window/gap reflections)
#define LASER_TIMEOUT_MS     30000  // maximum single crossing duration before gate resets
#define LASER_INVERT         0      // 0: A->B enters (-1), B->A leaves (+1); 1: swapped
#define LASER_TIMING_BUDGET_US 33000  // 33 ms per reading (~30 Hz continuous in Long mode)
