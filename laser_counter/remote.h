#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
void REMOTE_init();
void REMOTE_process();
bool REMOTE_wantsUpload();
void REMOTE_fillUpload(JsonDocument &doc);
void REMOTE_uploaded(const String &response);
