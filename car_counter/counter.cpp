#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <Preferences.h>
#include <freertos/semphr.h>
#include "config.h"
#include "counter.h"
#include "logger.h"

static SemaphoreHandle_t mutex = nullptr;
static Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_BRG + NEO_KHZ800);
static int capacity = DEFAULT_SPACES, freeSpaces = DEFAULT_SPACES;

// Called with the mutex held.
static void save() {
  Preferences prefs;
  if (!prefs.begin("counter", false)) { LOG_append("ERR saving count"); return; }
  prefs.putInt("capacity", capacity);
  prefs.putInt("free", freeSpaces);
  prefs.end();
}

// Called with the mutex held.
static void show() {
  uint32_t color = freeSpaces > 2 ? LED_COLOR_GREEN
                 : freeSpaces > 0 ? LED_COLOR_ORANGE
                 : LED_COLOR_RED;
  strip.fill(color);
  strip.show();
}

void COUNTER_init() {
  mutex = xSemaphoreCreateMutex();
  Preferences prefs;
  if (prefs.begin("counter", true)) {
    capacity = prefs.getInt("capacity", DEFAULT_SPACES);
    freeSpaces = constrain(prefs.getInt("free", capacity), 0, capacity);
    prefs.end();
  }
  strip.begin();
  strip.setBrightness(LED_BRIGHTNESS);
  show();
  LOG_printf("Free spaces: %d of %d", freeSpaces, capacity);
}

int COUNTER_free() {
  xSemaphoreTake(mutex, portMAX_DELAY); int value = freeSpaces; xSemaphoreGive(mutex);
  return value;
}

int COUNTER_capacity() {
  xSemaphoreTake(mutex, portMAX_DELAY); int value = capacity; xSemaphoreGive(mutex);
  return value;
}

bool COUNTER_setCapacity(int value) {
  if (value < 1 || value > 99) return false;
  xSemaphoreTake(mutex, portMAX_DELAY);
  capacity = freeSpaces = value;
  save(); show();
  xSemaphoreGive(mutex);
  LOG_printf("Spaces set to %d", value);
  return true;
}

void COUNTER_adjust(int delta) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  int value = constrain(freeSpaces + delta, 0, capacity);
  bool changed = value != freeSpaces;
  if (changed) { freeSpaces = value; save(); show(); }
  xSemaphoreGive(mutex);
  if (changed) LOG_printf("Free spaces: %d", value);
}
