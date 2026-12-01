#pragma once
#include <ArduinoJson.h>
// Motion detection task: a crossing left to right takes a space (-1),
// right to left frees one (+1). Directions are as seen in the preview.
void DETECT_init();
// Tunables (pixel_diff, top, min_area, travel, end_frames, timeout_ms,
// settle_frames); config.h
// holds the defaults, set values are saved in NVS.
void DETECT_report(JsonObject out);
bool DETECT_set(const char *name, int value);
// Tuning snapshot waiting for upload: JPEG frames joined in `data`, their byte
// sizes as "a,b,c" and the detection result. Call DETECT_snapshotDone() once sent.
bool DETECT_snapshot(const uint8_t *&data, size_t &length, const char *&sizes, const char *&label);
void DETECT_snapshotDone();
