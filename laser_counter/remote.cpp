#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include "config.h"
#include "counter.h"
#include "http_client.h"
#include "logger.h"
#include "remote.h"
#include "sensors.h"
#include "uploader.h"
#include "wifi_connection.h"

static uint32_t rev = 0;
static String lastReport, sentReport;
static bool sendLog = false, wantUpload = false;
static bool trial = false, wifiChanged = false, sawDisconnect = false;
static uint32_t trialStart = 0;

void REMOTE_init() {
  Preferences prefs;
  if (prefs.begin("remote", true)) {
    rev = prefs.getUInt("rev", 0);
    trial = prefs.isKey("fallback");
    prefs.end();
  }
  if (trial) { trialStart = millis(); LOG_append("Remote: unconfirmed Wi-Fi/upload settings; trial restarted"); }
}

static String settingsJson() {
  JsonDocument doc;
  doc["capacity"] = COUNTER_capacity();
  JsonArray colors = doc["colors"].to<JsonArray>();
  for (int i = 0; i < 3; ++i) colors.add(COUNTER_color(i));
  SENSORS_report(doc["laser"].to<JsonObject>());
  String mode, ssid, password, url, token;
  WIFIC_credentials(mode, ssid, password);
  UPLOAD_credentials(url, token);
  doc["wifi"]["mode"] = mode;
  doc["wifi"]["ssid"] = ssid;
  doc["upload"]["url"] = url;
  String result; serializeJson(doc, result); return result;
}

bool REMOTE_wantsUpload() { return wantUpload; }

void REMOTE_fillUpload(JsonDocument &doc) {
  doc["rev"] = rev;
  sentReport = settingsJson();
  if (sentReport != lastReport) doc["settings"] = serialized(sentReport);
  if (!sendLog) return;
  char *log = (char *)malloc(LOG_CAPACITY);
  if (log) { LOG_get(log, LOG_CAPACITY); doc["log"] = log; free(log); }
  JsonObject status = doc["status"].to<JsonObject>();
  status["device"] = DEVICE_TYPE;
  status["version"] = FIRMWARE_VERSION;
  bool aOk = false, bOk = false;
  SENSORS_health(aOk, bOk);
  char sensorInfo[48];
  snprintf(sensorInfo, sizeof(sensorInfo), "2x TOF400 (A:%s, B:%s)", aOk ? "ok" : "fail", bOk ? "ok" : "fail");
  status["sensor"] = sensorInfo;
  status["rssi"] = WiFi.RSSI();
  status["ip"] = WiFi.localIP().toString();
  status["uptime_s"] = millis() / 1000;
  status["free_heap"] = ESP.getFreeHeap();
  status["ota_status"] = HTTPC_updateStatus();
  time_t now = time(nullptr);
  char clock[24];
  strftime(clock, sizeof(clock), "%Y-%m-%d %H:%M:%S", gmtime(&now));
  status["time_utc"] = clock;
}

static void saveFallback() {
  JsonDocument doc;
  String mode, ssid, password, url, token;
  WIFIC_credentials(mode, ssid, password);
  UPLOAD_credentials(url, token);
  doc["mode"] = mode; doc["ssid"] = ssid; doc["password"] = password;
  doc["url"] = url; doc["token"] = token;
  String value; serializeJson(doc, value);
  Preferences prefs;
  if (!prefs.begin("remote", false) || prefs.putString("fallback", value) != value.length())
    LOG_append("ERR Remote: could not save the previous Wi-Fi/upload settings");
  prefs.end();
}

static void endTrial() {
  trial = false;
  Preferences prefs;
  if (prefs.begin("remote", false)) { prefs.remove("fallback"); prefs.end(); }
}

static void apply(JsonObjectConst settings, uint32_t newRev) {
  LOG_printf("Remote: applying settings revision %lu", (unsigned long)newRev);
  if (settings["capacity"].is<int>()) COUNTER_setCapacity(settings["capacity"]);
  if (settings["free"].is<int>()) COUNTER_adjust(settings["free"].as<int>() - COUNTER_free());
  JsonArrayConst colors = settings["colors"];
  if (colors.size() == 3)
    for (int i = 0; i < 3; ++i)
      if (colors[i].as<uint32_t>() != COUNTER_color(i)) COUNTER_setColor(i, colors[i]);
  for (JsonPairConst item : settings["laser"].as<JsonObjectConst>()) SENSORS_set(item.key().c_str(), item.value());

  JsonObjectConst wifi = settings["wifi"], upload = settings["upload"];
  if (!wifi.isNull() || !upload.isNull()) {
    if (!trial) saveFallback();
    trial = true; trialStart = millis();
    String mode, ssid, password, url, token;
    WIFIC_credentials(mode, ssid, password);
    UPLOAD_credentials(url, token);
    if (!wifi.isNull()) {
      wifiChanged = true; sawDisconnect = false;
      if (!WIFIC_configure(wifi["mode"] | mode, wifi["ssid"] | ssid, wifi["password"] | password))
        LOG_append("ERR Remote: Wi-Fi settings rejected");
    }
    if (!upload.isNull() && !UPLOAD_configure(upload["url"] | url, upload["token"] | String()))
      LOG_append("ERR Remote: upload settings rejected");
  }

  rev = newRev;
  Preferences prefs;
  if (prefs.begin("remote", false)) { prefs.putUInt("rev", rev); prefs.end(); }
  wantUpload = true;
}

void REMOTE_uploaded(const String &response) {
  lastReport = sentReport;
  sendLog = wantUpload = false;
  if (trial && (!wifiChanged || sawDisconnect)) {
    endTrial();
    LOG_append("Remote: new Wi-Fi/upload settings work");
  }
  JsonDocument doc;
  if (deserializeJson(doc, response)) return;
  if (doc["send_log"] | false) sendLog = wantUpload = true;
  uint32_t serverRev = doc["rev"] | rev;
  if (serverRev == rev) return;
  if (doc["settings"].is<JsonObjectConst>()) apply(doc["settings"], serverRev);
  else {
    rev = serverRev;
    Preferences prefs;
    if (prefs.begin("remote", false)) { prefs.putUInt("rev", rev); prefs.end(); }
  }
}

void REMOTE_process() {
  if (!trial) return;
  if (WiFi.status() != WL_CONNECTED) sawDisconnect = true;
  if (millis() - trialStart < REMOTE_TRIAL_MS) return;
  Preferences prefs;
  String value;
  if (prefs.begin("remote", true)) { value = prefs.getString("fallback", ""); prefs.end(); }
  JsonDocument doc;
  if (!deserializeJson(doc, value)) {
    WIFIC_configure(doc["mode"] | "station", doc["ssid"] | "", doc["password"] | "");
    UPLOAD_configure(doc["url"] | "", doc["token"] | "");
  }
  endTrial();
  wifiChanged = false;
  LOG_printf("Remote: no upload worked with the new Wi-Fi/upload settings for %d min; previous ones restored",
             REMOTE_TRIAL_MS / 60000);
}
