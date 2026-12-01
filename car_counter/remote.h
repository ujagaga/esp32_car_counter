#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
// Settings exchange with the website, carried on the count upload: the device
// reports its settings when they change, applies settings the admin changed
// (one revision at a time) and sends its status and log when asked.
// Wi-Fi or upload changes from the website are kept only after an upload
// works with them; otherwise the previous ones return after REMOTE_TRIAL_MS.
void REMOTE_init();
void REMOTE_process();  // call from loop()
bool REMOTE_wantsUpload();
void REMOTE_fillUpload(JsonDocument &doc);
void REMOTE_uploaded(const String &response);  // after HTTP 200
