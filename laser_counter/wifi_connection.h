#pragma once
#include <Arduino.h>
void WIFIC_init();
void WIFIC_process();
bool WIFIC_configure(const String &mode, const String &ssid, const String &password);
void WIFIC_credentials(String &mode, String &ssid, String &password);
String WIFIC_scan();
String WIFIC_status();
