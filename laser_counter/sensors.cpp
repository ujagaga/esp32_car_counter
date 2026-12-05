#include <Arduino.h>
#include <Preferences.h>
#include <VL53L1X.h>
#include <Wire.h>
#include <freertos/semphr.h>
#include "config.h"
#include "counter.h"
#include "logger.h"
#include "sensors.h"

namespace {

enum GateState { GATE_IDLE = 0, GATE_ACTIVE = 1, GATE_WAIT_CLEAR = 2 };
enum Edge { EDGE_NONE = 0, EDGE_A = 1, EDGE_B = 2, EDGE_BOTH = 3 };

struct Tunable {
  const char *name;
  int *value;
  int minVal;
  int maxVal;
};

struct SensorChannel {
  const char *label;
  int xshutPin;
  uint8_t address;
  VL53L1X dev;
  bool ok = false;
  uint8_t errCount = 0;
  uint16_t lastMm = 0;
  uint8_t lastStatus = VL53L1X::None;
  bool occupied = false;
  uint32_t lastInRangeMs = 0;
  uint32_t nextRetryMs = 0;
};

SemaphoreHandle_t mutex = nullptr;

int thresholdMm  = LASER_THRESHOLD_MM;
int minDistMm    = LASER_MIN_DIST_MM;
int hysteresisMm = LASER_HYSTERESIS_MM;
int minOverlapMs = LASER_MIN_OVERLAP_MS;
int clearMs      = LASER_CLEAR_MS;
int timeoutMs    = LASER_TIMEOUT_MS;
int invertDir    = LASER_INVERT;

const Tunable TUNABLES[] = {
  {"threshold_mm",   &thresholdMm,  200,  4000},
  {"min_dist_mm",    &minDistMm,    0,    1000},
  {"hysteresis_mm",  &hysteresisMm, 0,    1000},
  {"min_overlap_ms", &minOverlapMs, 20,   5000},
  {"clear_ms",       &clearMs,      0,    2000},
  {"timeout_ms",     &timeoutMs,    2000, 120000},
  {"invert",         &invertDir,    0,    1},
};

SensorChannel sensorA{"A", TOF_A_XSHUT_PIN, TOF_A_ADDR};
SensorChannel sensorB{"B", TOF_B_XSHUT_PIN, TOF_B_ADDR};

GateState gateState = GATE_IDLE;
Edge firstEdge = EDGE_NONE, lastEdge = EDGE_NONE;
bool hadOverlap = false;
uint32_t passStartMs = 0, prevTickMs = 0, bothActiveMs = 0;
uint16_t minMmA = 9999, minMmB = 9999;

const char *gateStateName(GateState s) {
  switch (s) {
    case GATE_ACTIVE: return "active";
    case GATE_WAIT_CLEAR: return "wait_clear";
    default: return "idle";
  }
}

char edgeChar(Edge e) {
  return e == EDGE_A ? 'A' : e == EDGE_B ? 'B' : '?';
}

bool initSingle(SensorChannel &ch) {
  digitalWrite(ch.xshutPin, LOW);
  delay(10);
  digitalWrite(ch.xshutPin, HIGH);
  delay(10);

  ch.dev.setBus(&Wire);
  ch.dev.setTimeout(50);
  if (!ch.dev.init()) {
    ch.ok = false;
    ch.occupied = false;
    ch.nextRetryMs = millis() + 5000;
    return false;
  }
  ch.dev.setAddress(ch.address);
  ch.dev.setDistanceMode(VL53L1X::Long);
  ch.dev.setMeasurementTimingBudget(LASER_TIMING_BUDGET_US);
  ch.dev.startContinuous(LASER_TIMING_BUDGET_US / 1000);
  ch.ok = true;
  ch.errCount = 0;
  ch.occupied = false;
  ch.lastInRangeMs = 0;
  ch.lastStatus = VL53L1X::None;
  return true;
}

void initBothBoot() {
  // Hold both sensors in reset first so their default 0x29 address never collides.
  pinMode(sensorA.xshutPin, OUTPUT);
  pinMode(sensorB.xshutPin, OUTPUT);
  digitalWrite(sensorA.xshutPin, LOW);
  digitalWrite(sensorB.xshutPin, LOW);
  delay(15);

  bool okA = initSingle(sensorA);
  bool okB = initSingle(sensorB);
  LOG_printf("TOF400 init: A(0x%02X)=%s, B(0x%02X)=%s",
             sensorA.address, okA ? "OK" : "FAIL",
             sensorB.address, okB ? "OK" : "FAIL");
}

void pollChannel(SensorChannel &ch, uint32_t now, int thresh, int minD, int hyst, int clrMs) {
  if (!ch.ok) {
    if ((int32_t)(now - ch.nextRetryMs) >= 0) {
      bool ok = initSingle(ch);
      LOG_printf("TOF400 %s recovery: %s", ch.label, ok ? "OK" : "failed");
    }
    return;
  }

  if (!ch.dev.dataReady()) {
    // Release a stale occupied flag even if the sensor briefly stops reporting in-range hits.
    if (ch.occupied && (int32_t)(now - ch.lastInRangeMs) > clrMs + 250) {
      ch.occupied = false;
    }
    return;
  }

  ch.dev.read(false);
  if (ch.dev.timeoutOccurred() || ch.dev.last_status != 0) {
    if (++ch.errCount >= 10) {
      ch.ok = false;
      ch.occupied = false;
      ch.nextRetryMs = now + 5000;
      LOG_printf("ERR TOF400 %s I2C failure (status %u); resetting", ch.label, ch.dev.last_status);
    }
    return;
  }

  ch.errCount = 0;
  uint16_t mm = ch.dev.ranging_data.range_mm;
  uint8_t st = ch.dev.ranging_data.range_status;
  ch.lastMm = mm;
  ch.lastStatus = st;

  bool reliable = (st == VL53L1X::RangeValid ||
                   st == VL53L1X::RangeValidNoWrapCheckFail ||
                   st == VL53L1X::RangeValidMinRangeClipped);
  bool clearReading = (st == VL53L1X::OutOfBoundsFail || st == VL53L1X::SignalFail);

  if (!ch.occupied) {
    if (reliable && (int)mm >= minD && (int)mm <= thresh) {
      ch.occupied = true;
      ch.lastInRangeMs = now;
    }
  } else {
    int releaseMm = min(4000, thresh + hyst);
    if (reliable && (int)mm >= minD && (int)mm <= releaseMm) {
      ch.lastInRangeMs = now;
    } else if ((clearReading || reliable) && (int32_t)(now - ch.lastInRangeMs) >= clrMs) {
      ch.occupied = false;
    } else if ((int32_t)(now - ch.lastInRangeMs) >= clrMs + 150) {
      // Also release if noisy status (e.g. ambient sunlight sigma fail) persists past clearMs.
      ch.occupied = false;
    }
  }
}

void updateGate(uint32_t now, int overlapReqMs, int passTimeoutMs, int invert) {
  bool occA = sensorA.occupied;
  bool occB = sensorB.occupied;

  if (gateState == GATE_IDLE) {
    if (!occA && !occB) return;
    gateState = GATE_ACTIVE;
    firstEdge = (occA && occB) ? EDGE_BOTH : (occA ? EDGE_A : EDGE_B);
    lastEdge = firstEdge;
    hadOverlap = false;
    passStartMs = prevTickMs = now;
    bothActiveMs = 0;
    minMmA = occA ? sensorA.lastMm : 9999;
    minMmB = occB ? sensorB.lastMm : 9999;
    return;
  }

  if (gateState == GATE_WAIT_CLEAR) {
    if (!occA && !occB) {
      gateState = GATE_IDLE;
      LOG_append("Laser: sensors clear; gate ready");
    }
    return;
  }

  // GATE_ACTIVE
  uint32_t dt = now - prevTickMs;
  prevTickMs = now;

  if (occA && sensorA.lastMm < minMmA) minMmA = sensorA.lastMm;
  if (occB && sensorB.lastMm < minMmB) minMmB = sensorB.lastMm;

  if (occA && occB) {
    bothActiveMs += dt;
    if ((int32_t)bothActiveMs >= overlapReqMs) hadOverlap = true;
  } else if (occA) {
    lastEdge = EDGE_A;
  } else if (occB) {
    lastEdge = EDGE_B;
  }

  if (!occA && !occB) {
    uint32_t totalMs = now - passStartMs;
    if (!hadOverlap) {
      LOG_printf("Laser: ignored single-sensor pass on %c (pedestrian?; overlap %lu ms, total %lu ms)",
                 edgeChar(firstEdge), (unsigned long)bothActiveMs, (unsigned long)totalMs);
    } else if (firstEdge == EDGE_BOTH || lastEdge == EDGE_BOTH) {
      LOG_printf("Laser: ambiguous direction (simultaneous edge; overlap %lu ms)",
                 (unsigned long)bothActiveMs);
    } else if (firstEdge == lastEdge) {
      LOG_printf("Laser: reversed on %c (did not cross; overlap %lu ms, total %lu ms)",
                 edgeChar(firstEdge), (unsigned long)bothActiveMs, (unsigned long)totalMs);
    } else {
      bool aToB = (firstEdge == EDGE_A && lastEdge == EDGE_B);
      bool entering = invert ? !aToB : aToB;
      COUNTER_adjust(entering ? -1 : 1);
      LOG_printf("Laser: %s (%c->%c, overlap %lu ms, total %lu ms, min %u/%u mm)",
                 entering ? "car entering" : "car leaving",
                 edgeChar(firstEdge), edgeChar(lastEdge),
                 (unsigned long)bothActiveMs, (unsigned long)totalMs,
                 (unsigned)minMmA, (unsigned)minMmB);
    }
    gateState = GATE_IDLE;
    return;
  }

  if ((int32_t)(now - passStartMs) >= passTimeoutMs) {
    LOG_printf("Laser: crossing timeout (%lu ms); waiting for sensors to clear",
               (unsigned long)(now - passStartMs));
    gateState = GATE_WAIT_CLEAR;
  }
}

void sensorTask(void *) {
  initBothBoot();
  for (;;) {
    uint32_t now = millis();
    xSemaphoreTake(mutex, portMAX_DELAY);
    int thresh = thresholdMm, minD = minDistMm, hyst = hysteresisMm;
    int overlapReq = minOverlapMs, clr = clearMs, tout = timeoutMs, inv = invertDir;
    pollChannel(sensorA, now, thresh, minD, hyst, clr);
    pollChannel(sensorB, now, thresh, minD, hyst, clr);
    updateGate(now, overlapReq, tout, inv);
    xSemaphoreGive(mutex);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

}  // namespace

void SENSORS_init() {
  mutex = xSemaphoreCreateMutex();
  Preferences prefs;
  if (prefs.begin("laser", true)) {
    for (const auto &t : TUNABLES) {
      *t.value = constrain(prefs.getInt(t.name, *t.value), t.minVal, t.maxVal);
    }
    prefs.end();
  }
  // 50 kHz I2C tolerates 1-2+ m sensor cables much better than 400 kHz.
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN, 50000);
  xTaskCreate(sensorTask, "tof400", 4096, nullptr, 1, nullptr);
}

void SENSORS_report(JsonObject out) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  for (const auto &t : TUNABLES) out[t.name] = *t.value;
  xSemaphoreGive(mutex);
}

bool SENSORS_set(const char *name, int value) {
  for (const auto &t : TUNABLES) {
    if (strcmp(t.name, name) != 0) continue;
    int clamped = constrain(value, t.minVal, t.maxVal);
    xSemaphoreTake(mutex, portMAX_DELAY);
    *t.value = clamped;
    xSemaphoreGive(mutex);
    Preferences prefs;
    if (prefs.begin("laser", false)) {
      prefs.putInt(t.name, clamped);
      prefs.end();
    }
    LOG_printf("Laser setting %s = %d", t.name, clamped);
    return true;
  }
  return false;
}

String SENSORS_statusJson() {
  JsonDocument doc;
  xSemaphoreTake(mutex, portMAX_DELAY);
  doc["a_ok"] = sensorA.ok;
  doc["a_mm"] = sensorA.lastMm;
  doc["a_status"] = sensorA.lastStatus;
  doc["a_occ"] = sensorA.occupied;
  doc["b_ok"] = sensorB.ok;
  doc["b_mm"] = sensorB.lastMm;
  doc["b_status"] = sensorB.lastStatus;
  doc["b_occ"] = sensorB.occupied;
  doc["state"] = gateStateName(gateState);
  for (const auto &t : TUNABLES) doc[t.name] = *t.value;
  xSemaphoreGive(mutex);
  String out;
  serializeJson(doc, out);
  return out;
}

void SENSORS_health(bool &aOk, bool &bOk) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  aOk = sensorA.ok;
  bOk = sensorB.ok;
  xSemaphoreGive(mutex);
}
