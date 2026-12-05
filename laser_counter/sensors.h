#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Two TOF400 (VL53L1X) distance sensors placed 2 m apart across the lane.
// A car covers both sensors simultaneously; a pedestrian triggers only one at a time.
void SENSORS_init();

// Tunables saved in NVS ("laser" namespace); config.h holds defaults.
void SENSORS_report(JsonObject out);
bool SENSORS_set(const char *name, int value);

// Live readings, sensor health, gate state, and tunables for the local UI and status API.
String SENSORS_statusJson();
void SENSORS_health(bool &aOk, bool &bOk);
