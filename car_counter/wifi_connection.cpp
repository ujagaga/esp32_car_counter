#include "wifi_connection.h"
#include "config.h"
#include "logger.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <freertos/semphr.h>
static SemaphoreHandle_t mutex = nullptr;
static String stationSSID, stationPassword;
static bool stationEnabled = true, stationOnly = false, pending = false, wasConnected = false, apOn = false;
static uint32_t applyAt = 0, lostAt = 0;
static void applyStation() {
  WiFi.disconnect(false, false);
  if (stationEnabled && stationSSID.length()) {
    WiFi.begin(stationSSID.c_str(), stationPassword.c_str());
    LOG_append(stationOnly ? "Wi-Fi: joining station network; setup AP only after 5 min offline"
                           : "Wi-Fi: joining station network; setup AP remains available");
  } else LOG_append("Wi-Fi: access-point-only mode");
}
static int chooseAPChannel() {
  const int candidates[] = {1, 6, 11};
  int scores[3] = {};
  int count = WiFi.scanNetworks(false, true);
  for (int i = 0; i < count; ++i) {
    int strength = constrain(100 + WiFi.RSSI(i), 1, 100);
    for (unsigned c = 0; c < 3; ++c) {
      int overlap = 5 - abs(WiFi.channel(i) - candidates[c]);
      if (overlap > 0) scores[c] += strength * overlap;
    }
  }
  WiFi.scanDelete();
  unsigned best = 0;
  for (unsigned c = 1; c < 3; ++c) if (scores[c] < scores[best]) best = c;
  return candidates[best];
}
static void setAP(bool on) {
  apOn = on;
  if (!on) { WiFi.softAPdisconnect(true); LOG_append("Wi-Fi: setup AP off"); return; }
  WiFi.softAPConfig(IPAddress(192,168,4,1), IPAddress(192,168,4,1), IPAddress(255,255,255,0));
  if (!WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD, chooseAPChannel())) LOG_append("ERR Wi-Fi AP startup failed");
  else LOG_append("Wi-Fi: setup AP ready at http://192.168.4.1/");
}
void WIFIC_init() {
  mutex = xSemaphoreCreateMutex();
  stationSSID = WIFI_DEFAULT_SSID;
  stationPassword = WIFI_DEFAULT_PASSWORD;
  Preferences prefs;
  if (prefs.begin("camWiFi", true)) {
    String stored = prefs.getString("config", "");
    JsonDocument doc;
    if (stored.length() && !deserializeJson(doc, stored) && doc["ssid"].is<String>() && doc["password"].is<String>()) {
      stationSSID = doc["ssid"].as<String>();
      stationPassword = doc["password"].as<String>();
      stationEnabled = doc["station"] | true;
      stationOnly = doc["ap_off"] | false;
    }
    prefs.end();
  }
  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.setMinSecurity(WIFI_AUTH_OPEN); // Permit explicitly configured open networks.
  if (!stationOnly) setAP(true);
  applyStation();
  if (MDNS.begin(HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    LOG_append("mDNS: http://" HOSTNAME ".local/");
  } else LOG_append("ERR mDNS startup failed");
}
bool WIFIC_configure(const String &mode, const String &ssid, const String &password) {
  if (!mutex || (mode != "ap" && mode != "station" && mode != "station_only") || ssid.length() > 32 ||
      password.length() > 63 || strlen(ssid.c_str()) != ssid.length() ||
      strlen(password.c_str()) != password.length() || (mode != "ap" && ssid.isEmpty()) ||
      (password.length() && password.length() < 8)) return false;
  JsonDocument doc;
  doc["station"] = mode != "ap";
  doc["ap_off"] = mode == "station_only";
  doc["ssid"] = ssid;
  doc["password"] = password;
  String value; serializeJson(doc, value);
  xSemaphoreTake(mutex, portMAX_DELAY);
  Preferences prefs;
  bool ok = prefs.begin("camWiFi", false);
  if (ok) {
    ok = prefs.getString("config", "") == value || prefs.putString("config", value) == value.length();
    prefs.end();
  }
  if (ok) {
    stationEnabled = mode != "ap";
    stationOnly = mode == "station_only";
    stationSSID = ssid; stationPassword = password;
    applyAt = millis() + 1000; pending = true;
  }
  xSemaphoreGive(mutex);
  LOG_append(ok ? "Wi-Fi: configuration saved; applying shortly" : "ERR Wi-Fi settings could not be saved");
  return ok;
}
void WIFIC_process() {
  if (!mutex) return;
  xSemaphoreTake(mutex, portMAX_DELAY);
  if (pending && (int32_t)(millis() - applyAt) >= 0) {
    pending = false; applyStation();
  }
  bool onlyStation = stationOnly, waiting = pending;
  xSemaphoreGive(mutex);
  bool connected = WiFi.status() == WL_CONNECTED;
  if (connected != wasConnected) {
    wasConnected = connected;
    if (connected) LOG_printf("Wi-Fi connected: %s", WiFi.localIP().toString().c_str());
    else { lostAt = millis(); LOG_append("Wi-Fi disconnected"); }
  }
  // Station only: the setup AP runs only after WIFI_AP_FALLBACK_MS without a connection.
  bool wantAP = !onlyStation || (!connected && millis() - lostAt >= WIFI_AP_FALLBACK_MS);
  if (!waiting && wantAP != apOn) setAP(wantAP);
}
void WIFIC_credentials(String &mode, String &ssid, String &password) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  mode = stationOnly ? "station_only" : stationEnabled ? "station" : "ap";
  ssid = stationSSID; password = stationPassword;
  xSemaphoreGive(mutex);
}
String WIFIC_scan() {
  int count = WiFi.scanNetworks(false, true);
  if (count < 0) return "";
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  for (int i = 0; i < count; ++i) {
    JsonObject item = list.add<JsonObject>();
    item["ssid"] = WiFi.SSID(i);
    item["rssi"] = WiFi.RSSI(i);
    item["channel"] = WiFi.channel(i);
    item["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  String result; serializeJson(doc, result); return result;
}
String WIFIC_status() {
  JsonDocument doc;
  if (mutex) xSemaphoreTake(mutex, portMAX_DELAY);
  doc["mode"] = stationOnly ? "station_only" : stationEnabled ? "station" : "ap";
  doc["ssid"] = stationSSID;
  if (mutex) xSemaphoreGive(mutex);
  doc["connected"] = WiFi.status() == WL_CONNECTED;
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = WiFi.RSSI();
  doc["ap_ssid"] = WIFI_AP_SSID;
  doc["ap_ip"] = WiFi.softAPIP().toString();
  String result; serializeJson(doc, result); return result;
}
