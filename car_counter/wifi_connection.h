#pragma once
#include <Arduino.h>
void WIFIC_init();
void WIFIC_process();
// Queue a saved configuration to apply after the HTTP response has been sent.
bool WIFIC_configure(const String &mode, const String &ssid, const String &password);
String WIFIC_status();
// Saved configuration (mode as WIFIC_configure takes it), for a later restore.
void WIFIC_credentials(String &mode, String &ssid, String &password);
// Scans nearby networks (blocks about 2-3 s); returns a JSON array, or "" on failure.
String WIFIC_scan();
