#pragma once
#define FIRMWARE_VERSION 31
#define OTA_GITHUB_REPOSITORY "ujagaga/esp32_car_counter"
#define OTA_GITHUB_BRANCH "main"
#define OTA_FIRMWARE_DIRECTORY "car_counter"
#define OTA_CHECK_INTERVAL_MS 600000  // also check GitHub every 10 min while connected
// Setup AP remains available even when joining another network fails.
#define WIFI_AP_SSID "CarCounter"
#define WIFI_AP_PASSWORD ""
// "Station only" mode starts the setup AP after this long without a connection.
#define WIFI_AP_FALLBACK_MS 300000
// mDNS / DHCP name: the UI is reachable at http://<name>.local/
#define HOSTNAME "carcounter"
// Empty: set the station network on the setup page. The repo and binaries are public.
#define WIFI_DEFAULT_SSID ""
#define WIFI_DEFAULT_PASSWORD ""
// ESP32-S3-WROOM CAM board (Freenove / ESP32-S3-EYE layout), OV5640.
#define CAM_PIN_PWDN  -1
#define CAM_PIN_RESET -1
#define CAM_PIN_XCLK  15
#define CAM_PIN_SDA   4
#define CAM_PIN_SCL   5
#define CAM_PIN_D0    11
#define CAM_PIN_D1    9
#define CAM_PIN_D2    8
#define CAM_PIN_D3    10
#define CAM_PIN_D4    12
#define CAM_PIN_D5    18
#define CAM_PIN_D6    17
#define CAM_PIN_D7    16
#define CAM_PIN_VSYNC 6
#define CAM_PIN_HREF  7
#define CAM_PIN_PCLK  13
// WS2811 status strip: whole strip green (>2 free), orange (1-2), red (0).
#define LED_PIN        14
#define LED_COUNT      10
#define LED_BRIGHTNESS 64   // 0-255, scales all colors; each LED draws up to ~60 mA at 255 white
// Default strip colors (0xRRGGBB); changes made on the settings page are saved and win.
#define LED_COLOR_GREEN  0x00FF00   // more than 2 free
#define LED_COLOR_ORANGE 0xFF5000   // 2 or 1 free
#define LED_COLOR_RED    0xFF0000   // full
// Free spaces used until a different number is saved on the web page.
#define DEFAULT_SPACES 9
// Website upload of the free count. The token is set on the settings page (repo is public).
#define UPLOAD_DEFAULT_URL  "https://parking.radinaradionica.com/api/count"
#define UPLOAD_INTERVAL_MS  180000  // upload even without a change, so the website sees the device is online
#define UPLOAD_RETRY_MS     30000   // retry delay after a failed upload
// Tuning snapshots uploaded to the website (upload URL with /snapshot in place of /count):
// start, peak and end frame of a pass, and one frame of the empty lane when exposure is locked.
#define SNAPSHOT_GAP_MS     120000   // at most one uncounted pass per 2 min, so false triggers cannot flood the Wi-Fi; counted passes always
#define EMPTY_LANE_GAP_MS   3600000  // at most one empty-lane frame per hour
// Wi-Fi/upload settings changed on the website are undone unless an upload works within this time.
#define REMOTE_TRIAL_MS     600000
// Motion detection defaults (simple test settings: anything crossing the picture counts).
// Values set on the website are saved in NVS and win.
#define DETECT_PIXEL_DIFF  30     // gray-level change (0-255) that marks a pixel as changed
#define DETECT_TOP         55     // % of height: only rows below this are checked (the wall cars pass in front of)
#define DETECT_MIN_AREA    3      // % of checked pixels that must change to count as motion
#define DETECT_TRAVEL      40     // % of width the motion must move from start to end to count as a crossing
#define DETECT_END_FRAMES  3      // frames without motion that end a crossing
#define DETECT_TIMEOUT_MS  10000  // longer motion is treated as a scene change
#define EXPOSURE_ADJUST_MS   5000     // auto exposure runs at boot and after each pass (at night the lamp is still on) for this long (logs: settled in 2-3 s hourly, 4 s at boot), then exposure and gain stay locked for detection
#define DETECT_SETTLE_FRAMES 6    // changed but still frames that make the change the new background (lamp, light)
#define DETECT_MIN_PEAK    35     // % changed area a pass must reach to count (people stay smaller than cars)
#define DETECT_MIN_MS      2000   // ms a pass must last to count (bikes and people near the camera cross in under 1.5 s, cars 2.6 s or more)
#define DETECT_EDGE        25     // % of width: entering must start within this of the left edge, leaving within this of the right
#define DETECT_LIGHT_STEP  80     // % of checked pixels changed since the previous frame that marks the lamp switching (background reset)
#define DETECT_BRIGHT_HOLD_MS 90000  // a brighter idle picture must last this long before exposure relocks (the lamp stays on ~25-40 s, daylight stays)
#define DETECT_NIGHT_GRAY  20     // idle mean gray at or under this (lamp off, dusk) means night
#define DETECT_NIGHT_HOLD_MS 1800000  // night mode lasts this long after the last dark idle frame
