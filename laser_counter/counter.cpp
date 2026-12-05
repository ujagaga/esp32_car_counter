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
static int resetDay = -1;  // UTC day (days since 1970) of the last midnight reset
static uint32_t colors[3] = {LED_COLOR_GREEN, LED_COLOR_ORANGE, LED_COLOR_RED};

// Called with the mutex held.
static void save() {
  Preferences prefs;
  if (!prefs.begin("counter", false)) { LOG_append("ERR saving count"); return; }
  prefs.putInt("capacity", capacity);
  prefs.putInt("free", freeSpaces);
  prefs.putInt("day", resetDay);
  prefs.putBytes("colors", colors, sizeof(colors));
  prefs.end();
}

// Called with the mutex held.
static void show() {
  strip.fill(colors[freeSpaces > 2 ? 0 : freeSpaces > 0 ? 1 : 2]);
  strip.show();
}

void COUNTER_init() {
  mutex = xSemaphoreCreateMutex();
  Preferences prefs;
  if (prefs.begin("counter", true)) {
    capacity = prefs.getInt("capacity", DEFAULT_SPACES);
    freeSpaces = constrain(prefs.getInt("free", capacity), 0, capacity);
    resetDay = prefs.getInt("day", -1);
    if (prefs.getBytesLength("colors") == sizeof(colors)) prefs.getBytes("colors", colors, sizeof(colors));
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

void COUNTER_process() {
  time_t now = time(nullptr);
  if (now < 1704067200) return;  // clock not set by NTP yet
  int day = now / 86400;
  xSemaphoreTake(mutex, portMAX_DELAY);
  bool first = resetDay < 0, reset = !first && day != resetDay;
  if (first || reset) {
    resetDay = day;
    if (reset) freeSpaces = capacity;
    save(); show();
  }
  xSemaphoreGive(mutex);
  if (reset) LOG_printf("Midnight UTC: free spaces reset to %d", capacity);
}

void COUNTER_adjust(int delta) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  int value = constrain(freeSpaces + delta, 0, capacity);
  bool changed = value != freeSpaces;
  if (changed) { freeSpaces = value; save(); show(); }
  xSemaphoreGive(mutex);
  if (changed) LOG_printf("Free spaces: %d", value);
}

uint32_t COUNTER_color(int index) {
  xSemaphoreTake(mutex, portMAX_DELAY); uint32_t value = colors[index]; xSemaphoreGive(mutex);
  return value;
}

bool COUNTER_setColor(int index, uint32_t rgb) {
  if (index < 0 || index > 2 || rgb > 0xFFFFFF) return false;
  xSemaphoreTake(mutex, portMAX_DELAY);
  colors[index] = rgb;
  save(); show();
  xSemaphoreGive(mutex);
  LOG_printf("LED color %d set to 0x%06lX", index, (unsigned long)rgb);
  return true;
}
