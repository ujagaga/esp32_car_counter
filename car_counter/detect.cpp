#include <Arduino.h>
#include <jpeg_decoder.h>
#include <Preferences.h>
#include "camera.h"
#include "config.h"
#include "counter.h"
#include "detect.h"
#include "logger.h"

static uint8_t *jpeg = nullptr, *rgb = nullptr, *gray = nullptr, *background = nullptr;
static size_t jpegSize = 0, rgbSize = 0, pixels = 0;

struct Tunable { const char *name; int minimum, maximum; volatile int value; };
static Tunable tunables[] = {
  {"pixel_diff", 1, 255, DETECT_PIXEL_DIFF},
  {"top", 0, 95, DETECT_TOP},
  {"min_area", 1, 100, DETECT_MIN_AREA},
  {"edge", 5, 50, DETECT_EDGE},
  {"end_frames", 1, 100, DETECT_END_FRAMES},
  {"timeout_ms", 1000, 120000, DETECT_TIMEOUT_MS},
};
enum { PIXEL_DIFF, TOP, MIN_AREA, EDGE, END_FRAMES, TIMEOUT_MS };

static bool ensure(uint8_t *&buffer, size_t &size, size_t needed) {
  if (needed <= size) return true;
  free(buffer);
  buffer = (uint8_t *)ps_malloc(needed);
  size = buffer ? needed : 0;
  return buffer != nullptr;
}

// Captures one frame and converts it to a small grayscale image in `gray`.
// Returns false when no frame is available. Sets `resized` when the image
// size changed (then the background must be rebuilt).
static bool grab(uint16_t &width, uint16_t &height, bool &resized) {
  camera_fb_t *frame = CAM_Capture();
  if (!frame) return false;
  // Copy and release the frame at once, so decoding does not hold up the stream.
  bool ok = frame->format == PIXFORMAT_JPEG && ensure(jpeg, jpegSize, frame->len);
  size_t length = frame->len;
  if (ok) memcpy(jpeg, frame->buf, length);
  CAM_Dispose(frame);
  if (!ok) return false;

  esp_jpeg_image_cfg_t cfg = {};
  cfg.indata = jpeg; cfg.indata_size = length;
  cfg.out_format = JPEG_IMAGE_FORMAT_RGB888; cfg.out_scale = JPEG_IMAGE_SCALE_1_8;
  esp_jpeg_image_output_t info;
  if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK || !ensure(rgb, rgbSize, info.output_len)) return false;
  cfg.outbuf = rgb; cfg.outbuf_size = rgbSize;
  if (esp_jpeg_decode(&cfg, &info) != ESP_OK) return false;

  size_t count = (size_t)info.width * info.height;
  resized = count != pixels;
  if (resized) {
    free(gray); free(background);
    gray = (uint8_t *)ps_malloc(count);
    background = (uint8_t *)ps_malloc(count);
    pixels = gray && background ? count : 0;
    if (!pixels) return false;
  }
  for (size_t i = 0; i < count; ++i)
    gray[i] = (rgb[i * 3] + 2 * rgb[i * 3 + 1] + rgb[i * 3 + 2]) >> 2;
  width = info.width; height = info.height;
  return true;
}

static void detectTask(void *) {
  bool active = false;
  int startX = 0, lastX = 0, quiet = 0;
  int frames = 0, minX = 0, maxX = 0, peakArea = 0, endArea = 0;  // per-pass stats for the log
  uint32_t startedAt = 0;
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(50));
    uint16_t width, height;
    bool resized;
    if (!grab(width, height, resized)) { vTaskDelay(pdMS_TO_TICKS(500)); continue; }
    if (resized) {
      memcpy(background, gray, pixels);
      active = false;
      LOG_printf("Detect: %ux%u grayscale", width, height);
      continue;
    }

    // Count changed pixels below DETECT_TOP and their mean column (0-100% of the width).
    int pixelDiff = tunables[PIXEL_DIFF].value;
    uint16_t top = height * tunables[TOP].value / 100;
    uint32_t changed = 0, sumX = 0;
    for (uint16_t y = top; y < height; ++y)
      for (uint16_t x = 0; x < width; ++x) {
        size_t i = (size_t)y * width + x;
        if (abs(gray[i] - background[i]) > pixelDiff) { ++changed; sumX += x; }
      }
    bool motion = changed * 100 >= (uint32_t)(height - top) * width * tunables[MIN_AREA].value;
    int x = motion ? (int)(sumX * 100 / changed / width) : 0;
    int area = changed * 100 / ((uint32_t)(height - top) * width);

    if (!active) {
      if (motion) {
        active = true; startX = lastX = minX = maxX = x; quiet = 0; startedAt = millis();
        frames = 1; peakArea = area; endArea = 0;
        LOG_printf("Detect: motion starts at %d%%", x);
      } else {
        // Follow slow light changes while nothing moves.
        for (size_t i = 0; i < pixels; ++i) background[i] += (gray[i] - background[i]) / 4;
      }
      continue;
    }
    ++frames;
    if (motion) {
      lastX = x; quiet = 0; endArea = 0;
      minX = min(minX, x); maxX = max(maxX, x); peakArea = max(peakArea, area);
    } else {
      endArea = max(endArea, area);
      ++quiet;
    }
    if (!motion && quiet >= tunables[END_FRAMES].value) {
      active = false;
      LOG_printf("Detect: %lu ms, %d frames, x %d-%d%%, area max %d%%, end %d%%",
                 (unsigned long)(millis() - startedAt), frames, minX, maxX, peakArea, endArea);
      int edge = tunables[EDGE].value;
      if (startX < edge && lastX > 100 - edge) {
        LOG_printf("Detect: %d%% -> %d%%, car entering", startX, lastX);
        COUNTER_adjust(-1);
      } else if (startX > 100 - edge && lastX < edge) {
        LOG_printf("Detect: %d%% -> %d%%, car leaving", startX, lastX);
        COUNTER_adjust(1);
      } else LOG_printf("Detect: %d%% -> %d%%, not a crossing", startX, lastX);
    }
    if (active && millis() - startedAt > (uint32_t)tunables[TIMEOUT_MS].value) {
      // Something changed for good (light, moved camera): adopt it as background.
      active = false;
      memcpy(background, gray, pixels);
      LOG_append("Detect: motion too long; background reset");
    }
  }
}

void DETECT_report(JsonObject out) {
  for (const Tunable &t : tunables) out[t.name] = t.value;
}

bool DETECT_set(const char *name, int value) {
  for (Tunable &t : tunables) {
    if (strcmp(name, t.name)) continue;
    bool ok = value >= t.minimum && value <= t.maximum;
    if (ok) {
      t.value = value;
      Preferences prefs;
      ok = prefs.begin("detect", false) && prefs.putInt(t.name, value) == sizeof(int);
      prefs.end();
    }
    LOG_printf("Detect %s=%d: %s", name, value, ok ? "OK" : "ERR");
    return ok;
  }
  LOG_printf("ERR unknown detect setting %s", name);
  return false;
}

void DETECT_init() {
  Preferences prefs;
  if (prefs.begin("detect", true)) {
    for (Tunable &t : tunables) t.value = constrain(prefs.getInt(t.name, t.value), t.minimum, t.maximum);
    prefs.end();
  }
  xTaskCreate(detectTask, "detect", 8192, nullptr, 2, nullptr);
}
