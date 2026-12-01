#pragma once
#include <Arduino.h>
// Uploads the free count to the website: at once when it changes, and every
// UPLOAD_INTERVAL_MS anyway so the website can tell the device is online.
void UPLOAD_init();
void UPLOAD_process();  // call from loop()
// Saves the website URL; an empty token keeps the saved one. An empty URL disables uploads.
bool UPLOAD_configure(const String &url, const String &token);
String UPLOAD_status();
void UPLOAD_credentials(String &url, String &token);
