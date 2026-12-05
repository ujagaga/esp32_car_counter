#pragma once
#include <Arduino.h>
void UPLOAD_init();
void UPLOAD_process();
bool UPLOAD_configure(const String &url, const String &token);
void UPLOAD_credentials(String &url, String &token);
String UPLOAD_status();
