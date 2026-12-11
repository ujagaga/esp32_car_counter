#include <Arduino.h>
#include <atomic>
#include <jpeg_decoder.h>
#include <Preferences.h>
#include "camera.h"
#include "config.h"
#include "counter.h"
#include "detect.h"
#include "logger.h"

static uint8_t *jpeg = nullptr, *rgb = nullptr, *gray = nullptr, *background = nullptr, *previous = nullptr;
static size_t jpegSize = 0, rgbSize = 0, pixels = 0, jpegLength = 0;

// Tuning snapshots: copies of the start, peak and end frame of a pass, joined
// into `snap` and handed to the uploader while `snapReady` is set.
static uint8_t *frameCopy[3] = {}, *snap = nullptr;
static size_t frameCopySize[3] = {}, frameLength[3] = {}, snapSize = 0, snapLength = 0;
static char snapSizes[40], snapLabel[120];
static std::atomic<bool> snapReady{false};

struct Tunable { const char *name; int minimum, maximum; volatile int value; };
static Tunable tunables[] = {
  {"pixel_diff", 1, 255, DETECT_PIXEL_DIFF},
  {"top", 0, 95, DETECT_TOP},
  {"min_area", 1, 100, DETECT_MIN_AREA},
  {"travel", 10, 100, DETECT_TRAVEL},
  {"end_frames", 1, 100, DETECT_END_FRAMES},
  {"timeout_ms", 1000, 120000, DETECT_TIMEOUT_MS},
  {"settle_frames", 2, 100, DETECT_SETTLE_FRAMES},
  {"min_peak", 1, 100, DETECT_MIN_PEAK},
  {"min_ms", 0, 60000, DETECT_MIN_MS},
  {"edge", 1, 50, DETECT_EDGE},
};
enum { PIXEL_DIFF, TOP, MIN_AREA, TRAVEL, END_FRAMES, TIMEOUT_MS, SETTLE_FRAMES, MIN_PEAK, MIN_MS, EDGE };

static bool ensure(uint8_t *&buffer, size_t &size, size_t needed) {
  if (needed <= size) return true;
  free(buffer);
  buffer = (uint8_t *)ps_malloc(needed);
  size = buffer ? needed : 0;
  return buffer != nullptr;
}

// Copies the current camera JPEG into snapshot slot i.
static void keep(int i) {
  bool ok = ensure(frameCopy[i], frameCopySize[i], jpegLength);
  if (ok) memcpy(frameCopy[i], jpeg, jpegLength);
  frameLength[i] = ok ? jpegLength : 0;
}

// Hands slots 0..count-1 to the uploader; false while the previous ones are not uploaded yet.
static bool publish(int count, const char *label) {
  if (snapReady) return false;
  size_t total = 0;
  for (int i = 0; i < count; ++i) total += frameLength[i];
  if (!ensure(snap, snapSize, total)) return false;
  snapLength = 0; snapSizes[0] = 0;
  for (int i = 0; i < count; ++i) {
    if (!frameLength[i]) continue;  // copy failed; the size list leaves it out
    memcpy(snap + snapLength, frameCopy[i], frameLength[i]);
    snapLength += frameLength[i];
    snprintf(snapSizes + strlen(snapSizes), sizeof(snapSizes) - strlen(snapSizes), "%s%u",
             snapSizes[0] ? "," : "", (unsigned)frameLength[i]);
  }
  strlcpy(snapLabel, label, sizeof(snapLabel));
  snapReady = snapLength > 0;
  return snapReady;
}

bool DETECT_snapshot(const uint8_t *&data, size_t &length, const char *&sizes, const char *&label) {
  if (!snapReady) return false;
  data = snap; length = snapLength; sizes = snapSizes; label = snapLabel;
  return true;
}

void DETECT_snapshotDone() { snapReady = false; }

// Captures one frame and converts it to a small grayscale image in `gray`.
// Returns false when no frame is available. Sets `resized` when the image
// size changed (then the background must be rebuilt).
static bool grab(uint16_t &width, uint16_t &height, bool &resized) {
  camera_fb_t *frame = CAM_Capture();
  if (!frame) return false;
  // Copy and release the frame at once, so decoding does not hold up the stream.
  bool ok = frame->format == PIXFORMAT_JPEG && ensure(jpeg, jpegSize, frame->len);
  jpegLength = ok ? frame->len : 0;
  if (ok) memcpy(jpeg, frame->buf, jpegLength);
  CAM_Dispose(frame);
  if (!ok) return false;

  esp_jpeg_image_cfg_t cfg = {};
  cfg.indata = jpeg; cfg.indata_size = jpegLength;
  cfg.out_format = JPEG_IMAGE_FORMAT_RGB888; cfg.out_scale = JPEG_IMAGE_SCALE_1_8;
  esp_jpeg_image_output_t info;
  if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK || !ensure(rgb, rgbSize, info.output_len)) return false;
  cfg.outbuf = rgb; cfg.outbuf_size = rgbSize;
  if (esp_jpeg_decode(&cfg, &info) != ESP_OK) return false;

  size_t count = (size_t)info.width * info.height;
  resized = count != pixels;
  if (resized) {
    free(gray); free(background); free(previous);
    gray = (uint8_t *)ps_malloc(count);
    background = (uint8_t *)ps_malloc(count);
    previous = (uint8_t *)ps_malloc(count);
    pixels = gray && background && previous ? count : 0;
    if (!pixels) return false;
  }
  for (size_t i = 0; i < count; ++i)
    gray[i] = (rgb[i * 3] + 2 * rgb[i * 3 + 1] + rgb[i * 3 + 2]) >> 2;
  width = info.width; height = info.height;
  return true;
}

// Direction by the farthest point reached, not the last one: an entering car
// fades into the dark garage area, so its last frames show only what is left
// near the camera. Counts the pass; returns whether it was counted.
static bool judge(int startX, int minX, int maxX, int peakArea, uint32_t duration, int &reached, const char *&result) {
  int travel = tunables[TRAVEL].value, right = maxX - startX, left = startX - minX;
  reached = right >= left ? maxX : minX;
  result = "not a crossing";
  if (startX < 0) { reached = 0; return false; }  // night: no moving edge was seen
  if (max(right, left) < travel || right == left) return false;
  if (peakArea < tunables[MIN_PEAK].value) {
    result = "too small (person?)";
    return false;
  }
  if (duration < (uint32_t)tunables[MIN_MS].value) {
    result = "too short (bike/person?)";
    return false;
  }
  // A car comes in from the edge it enters at. The lamp lights the whole frame
  // at once, so a pass it starts begins mid-frame (2026-12-07 15:08, 15:28:
  // cars leaving counted as entering).
  bool entering = right > left;
  int edge = tunables[EDGE].value;
  if (entering ? startX > edge : startX < 100 - edge) {
    result = entering ? "car entering? started mid-frame (lamp?)" : "car leaving? started mid-frame (lamp?)";
    return false;
  }
  result = entering ? "car entering" : "car leaving";
  COUNTER_adjust(entering ? -1 : 1);
  return true;
}

static void detectTask(void *) {
  bool active = false;
  int startX = 0, lastX = 0, quiet = 0, still = 0;
  int frames = 0, minX = 0, maxX = 0, peakArea = 0, endArea = 0;  // per-pass stats for the log
  uint32_t startedAt = 0, lastSnap = 0, exposureAt = 0, lastEmpty = 0;
  bool adjusting = false, relock = true;
  char exposureLog[100] = "";  // mean gray each second while auto exposure runs
  uint32_t exposureSamples = 0;
  int lockGray = 0;  // mean gray of the checked rows when exposure was locked (or after a lamp switch)
  uint32_t brightSince = 0;  // when the idle picture became clearly brighter than at the lock (0: it is not)
  uint32_t darkAt = 0;  // last dark idle frame (0: none since boot)
  bool night = false;
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(50));
    uint16_t width, height;
    bool resized;
    if (!grab(width, height, resized)) { vTaskDelay(pdMS_TO_TICKS(500)); continue; }
    if (resized) {
      memcpy(background, gray, pixels);
      memcpy(previous, gray, pixels);
      active = false;
      LOG_printf("Detect: %ux%u grayscale", width, height);
      continue;
    }

    // Exposure is set at boot and right after each pass, so it matches the
    // light cars pass in (at night the lamp is still on after a pass); locked,
    // a passing car cannot brighten or darken the whole picture.
    if (!active && !adjusting && relock) {
      CAM_AutoExposure(true);
      adjusting = true; relock = false; exposureAt = millis(); exposureSamples = 0; exposureLog[0] = 0;
    }
    if (adjusting) {
      // Mean gray of the checked rows once per second, to see how long exposure takes to settle.
      if (millis() - exposureAt >= exposureSamples * 1000) {
        size_t first = (size_t)(height * tunables[TOP].value / 100) * width;
        uint32_t sum = 0;
        for (size_t i = first; i < pixels; ++i) sum += gray[i];
        size_t used = strlen(exposureLog);
        lockGray = sum / (pixels - first);
        snprintf(exposureLog + used, sizeof(exposureLog) - used, " %d", lockGray);
        ++exposureSamples;
      }
      if (millis() - exposureAt >= EXPOSURE_ADJUST_MS) {
        CAM_AutoExposure(false);
        adjusting = false;
        LOG_printf("Detect: exposure locked; gray each 1 s:%s", exposureLog);
        if (!lastEmpty || millis() - lastEmpty >= EMPTY_LANE_GAP_MS) {
          keep(0);  // empty lane with the exposure detection will use
          if (publish(1, "empty lane")) lastEmpty = millis();
        }
      }
      memcpy(background, gray, pixels);
      memcpy(previous, gray, pixels);
      continue;
    }

    // Count changed pixels below DETECT_TOP and their mean column (0-100% of the width),
    // and pixels that changed since the previous frame.
    int pixelDiff = tunables[PIXEL_DIFF].value;
    uint16_t top = height * tunables[TOP].value / 100;
    uint32_t changed = 0, sumX = 0, moved = 0, sumMovedX = 0, sumGray = 0;
    for (uint16_t y = top; y < height; ++y)
      for (uint16_t x = 0; x < width; ++x) {
        size_t i = (size_t)y * width + x;
        sumGray += gray[i];
        if (abs(gray[i] - background[i]) > pixelDiff) { ++changed; sumX += x; }
        if (abs(gray[i] - previous[i]) > pixelDiff) { ++moved; sumMovedX += x; }
      }
    memcpy(previous, gray, pixels);
    uint32_t minChanged = (uint32_t)(height - top) * width * tunables[MIN_AREA].value;
    bool motion = changed * 100 >= minChanged;
    int area = changed * 100 / ((uint32_t)(height - top) * width);
    int meanGray = sumGray / ((uint32_t)(height - top) * width);

    // Night: a dark idle picture (lamp off, dusk) was seen in the last
    // DETECT_NIGHT_HOLD_MS. Day mode keeps the tracking that works in daylight.
    if (!active && !motion && meanGray <= DETECT_NIGHT_GRAY) darkAt = millis();
    bool nowNight = darkAt && millis() - darkAt < DETECT_NIGHT_HOLD_MS;
    if (nowNight != night) {
      night = nowNight;
      LOG_printf("Detect: %s mode (gray %d)", night ? "night" : "day", meanGray);
    }

    // Position: mean column of pixels changed against the background by day.
    // At night the lamp, coming on over several frames as a car comes out of
    // the garage, changes the whole frame against the background and pins
    // that column mid-frame (2026-12-11 14:37, 16:02 exits missed, 15:29 an
    // exit counted entering). Then use pixels changed since the previous
    // frame instead: the car's moving edges; a slow lamp ramp stays under
    // pixel_diff from frame to frame.
    bool tracked = night ? motion && moved * 100 >= minChanged : motion;
    int x = !tracked ? 0 : night ? (int)(sumMovedX * 100 / moved / width) : (int)(sumX * 100 / changed / width);

    // The lamp switching on or off changes nearly every pixel in one frame:
    // take the new light as background and keep tracking. Against the old
    // light the whole frame stays changed and hides the car's position.
    // A pass in progress keeps its start and farthest points.
    int movedArea = moved * 100 / ((uint32_t)(height - top) * width);
    if (movedArea >= DETECT_LIGHT_STEP) {
      memcpy(background, gray, pixels);
      lockGray = meanGray;  // the lamp is not daylight: no relock for it
      LOG_printf("Detect: light changed (%d%% of pixels); background reset", movedArea);
      continue;
    }

    // Daylight rising on an exposure locked in the dark overexposes the
    // picture, and the brightening looked like a pass (2026-12-10 07:16, gray
    // 51 at the lock, 175 after). Relock once it is clearly brighter. Only
    // while nothing moves: headlights on a dark night lock start a pass instead.
    // The lamp also comes on over a few frames (under the light step); a
    // relock then blinded detection 5 s as the car passed (2026-12-10 and -11
    // evenings, v30's 5-levels-a-second rule missed the ramp from gray 5).
    // The lamp goes off again within a minute, daylight stays: relock only
    // once the brighter picture has lasted DETECT_BRIGHT_HOLD_MS.
    bool brighter = !active && !motion && meanGray * 2 >= lockGray * 3 && meanGray >= lockGray + 10;
    if (!brighter) brightSince = 0;
    else if (!brightSince) brightSince = millis();
    else if (millis() - brightSince >= DETECT_BRIGHT_HOLD_MS) {
      LOG_printf("Detect: picture brightened %d -> %d; relock", lockGray, meanGray);
      brightSince = 0;
      relock = true;
      continue;
    }

    if (!active) {
      if (motion) {
        active = true; lastX = minX = maxX = x; quiet = still = 0; startedAt = millis();
        startX = tracked ? x : -1;  // -1: no moving edge yet (night)
        frames = 1; peakArea = area; endArea = 0;
        LOG_printf("Detect: motion starts at %d%%%s", startX, night ? " (night)" : "");
        keep(0); keep(1);
      } else {
        // Follow slow light changes while nothing moves. Changed pixels follow
        // only 1 gray level per frame, so a car still under min_area as it
        // comes in is not blended into the background (it would leave a
        // changed patch behind and the pass would end as "scene settled").
        for (size_t i = 0; i < pixels; ++i) {
          int d = gray[i] - background[i];
          background[i] += abs(d) <= pixelDiff ? d / 4 : (d > 0 ? 1 : -1);
        }
      }
      continue;
    }
    ++frames;
    // A changed picture that stays still (lamp, light) is not a passing car.
    still = motion && moved * 100 < minChanged ? still + 1 : 0;
    if (tracked) {
      if (startX < 0) startX = minX = maxX = x;
      lastX = x;
      minX = min(minX, x); maxX = max(maxX, x);
    }
    if (motion) {
      quiet = 0; endArea = 0;
      if (area > peakArea) { peakArea = area; keep(1); }
    } else {
      endArea = max(endArea, area);
      ++quiet;
    }
    if (!motion && quiet >= tunables[END_FRAMES].value) {
      active = false; relock = true;
      LOG_printf("Detect: %lu ms, %d frames, x %d-%d%%, area max %d%%, end %d%%",
                 (unsigned long)(millis() - startedAt), frames, minX, maxX, peakArea, endArea);
      int reached;
      const char *result;
      bool counted = judge(startX, minX, maxX, peakArea, millis() - startedAt, reached, result);
      LOG_printf("Detect: %d%% -> %d%%, %s", startX, reached, result);
      // A counted pass always gets snapshots, so every count can be checked.
      if (counted || !lastSnap || millis() - lastSnap >= SNAPSHOT_GAP_MS) {
        char label[120];
        snprintf(label, sizeof(label), "%d%% -> %d%%, %s; %lu ms, %d frames, area max %d%%, end %d%%",
                 startX, reached, result, (unsigned long)(millis() - startedAt), frames, peakArea, endArea);
        keep(2);
        if (publish(3, label)) lastSnap = millis();
      }
    }
    bool settled = still >= tunables[SETTLE_FRAMES].value;
    if (active && (settled || millis() - startedAt > (uint32_t)tunables[TIMEOUT_MS].value)) {
      // Something changed for good (light, moved camera, a car stopping in view
      // before the turn): adopt it as background. A car may have crossed before
      // it, so the pass is still judged (the start edge rule keeps out lamp passes).
      const char *reason = settled ? "scene settled" : "motion too long";
      active = false; relock = true;
      memcpy(background, gray, pixels);
      int reached;
      const char *result;
      bool counted = judge(startX, minX, maxX, peakArea, millis() - startedAt, reached, result);
      LOG_printf("Detect: %s after %lu ms, %d%% -> %d%%, x %d-%d%%, area max %d%%; background reset; %s",
                 reason, (unsigned long)(millis() - startedAt), startX, lastX, minX, maxX, peakArea, result);
      if (counted || !lastSnap || millis() - lastSnap >= SNAPSHOT_GAP_MS) {
        char label[120];
        snprintf(label, sizeof(label), "%s, %d%% -> %d%%, %s; %d frames, area max %d%%, last %d%%",
                 reason, startX, reached, result, frames, peakArea, area);
        keep(2);
        if (publish(3, label)) lastSnap = millis();
      }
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
