#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <freertos/semphr.h>
#include <time.h>
#include "config.h"
#include "counter.h"
#include "detect.h"
#include "http_client.h"
#include "logger.h"
#include "remote.h"
#include "uploader.h"

// Root certificate bundle supplied by the installed ESP32 Arduino core.
extern const uint8_t bundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t bundleEnd[] asm("_binary_x509_crt_bundle_end");

static SemaphoreHandle_t mutex = nullptr;
static String url = UPLOAD_DEFAULT_URL, token;
static int sent = -1;              // last value the website accepted
static bool failed = false, tried = false;
static uint32_t lastTry = 0, lastOk = 0;
static int lastStatus = 0;

void UPLOAD_init() {
  mutex = xSemaphoreCreateMutex();
  Preferences prefs;
  if (prefs.begin("upload", true)) {
    url = prefs.getString("url", UPLOAD_DEFAULT_URL);
    token = prefs.getString("token", "");
    prefs.end();
  }
}

bool UPLOAD_configure(const String &newUrl, const String &newToken) {
  if (newUrl.length() > 200 || newToken.length() > 100 ||
      (newUrl.length() && !newUrl.startsWith("https://"))) return false;
  xSemaphoreTake(mutex, portMAX_DELAY);
  Preferences prefs;
  bool ok = prefs.begin("upload", false);
  if (ok) {
    ok = prefs.putString("url", newUrl) == newUrl.length() &&
         (newToken.isEmpty() || prefs.putString("token", newToken) == newToken.length());
    prefs.end();
  }
  if (ok) {
    url = newUrl;
    if (newToken.length()) token = newToken;
    sent = -1; failed = false; tried = false;  // upload again at once
  }
  xSemaphoreGive(mutex);
  LOG_append(ok ? "Upload: settings saved" : "ERR upload settings could not be saved");
  return ok;
}

void UPLOAD_credentials(String &currentUrl, String &currentToken) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  currentUrl = url; currentToken = token;
  xSemaphoreGive(mutex);
}

String UPLOAD_status() {
  JsonDocument doc;
  xSemaphoreTake(mutex, portMAX_DELAY);
  doc["url"] = url;
  doc["token_set"] = token.length() > 0;
  doc["failed"] = failed;
  doc["status"] = lastStatus;
  doc["last_ok_s"] = lastOk ? (int32_t)((millis() - lastOk) / 1000) : -1;
  xSemaphoreGive(mutex);
  String result; serializeJson(doc, result); return result;
}

// Sends a tuning snapshot to the upload URL with /snapshot in place of /count.
// Kept and retried while the website is unreachable; dropped once it answers.
static void uploadSnapshot(const String &target, const String &auth) {
  static uint32_t lastSnapTry = 0;
  static bool retrying = false;
  const uint8_t *data; size_t length; const char *sizes, *label;
  if (failed || !DETECT_snapshot(data, length, sizes, label) ||
      (retrying && millis() - lastSnapTry < UPLOAD_RETRY_MS)) return;
  lastSnapTry = millis();
  NetworkClientSecure client;
  client.setCACertBundle(bundleStart, bundleEnd - bundleStart);
  client.setHandshakeTimeout(15);
  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(30000);
  int status = -1;
  if (http.begin(client, target.substring(0, target.lastIndexOf('/')) + "/snapshot")) {
    http.addHeader("Content-Type", "image/jpeg");
    http.addHeader("Authorization", "Bearer " + auth);
    http.addHeader("X-Sizes", sizes);
    http.addHeader("X-Label", label);
    status = http.POST((uint8_t *)data, length);
    http.end();
  }
  retrying = status < 0;
  if (retrying) return;
  if (status != 200) LOG_printf("Snapshot: website answered %d; dropped", status);
  DETECT_snapshotDone();
}

void UPLOAD_process() {
  if (!mutex || WiFi.status() != WL_CONNECTED || HTTPC_fwUpdateInProgress()) return;
  if (time(nullptr) < 1704067200) return;  // TLS needs the NTP clock
  xSemaphoreTake(mutex, portMAX_DELAY);
  String target = url, auth = token;
  xSemaphoreGive(mutex);
  if (target.isEmpty() || auth.isEmpty()) return;
  uploadSnapshot(target, auth);

  int free = COUNTER_free();
  uint32_t wait = failed ? UPLOAD_RETRY_MS : free != sent || REMOTE_wantsUpload() ? 0 : UPLOAD_INTERVAL_MS;
  if (tried && millis() - lastTry < wait) return;
  tried = true; lastTry = millis();

  NetworkClientSecure client;
  client.setCACertBundle(bundleStart, bundleEnd - bundleStart);
  client.setHandshakeTimeout(15);
  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(15000);
  JsonDocument doc;
  doc["free"] = free;
  REMOTE_fillUpload(doc);
  String body, response;
  serializeJson(doc, body);
  doc.clear();
  int status = -1;
  if (http.begin(client, target)) {
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", "Bearer " + auth);
    status = http.POST(body);
    if (status == 200) response = http.getString();
    http.end();
  }
  bool ok = status == 200;
  // Log only changes between working and failing, not every periodic upload.
  if (!ok && !failed) {
    char tlsError[100] = "";
    client.lastError(tlsError, sizeof(tlsError));
    LOG_printf("Upload: failed (status %d; TLS: %s); retrying every %d s", status, tlsError, UPLOAD_RETRY_MS / 1000);
  } else if (ok && (failed || sent < 0)) LOG_printf("Upload: website updated (%d free)", free);
  xSemaphoreTake(mutex, portMAX_DELAY);
  lastStatus = status;
  failed = !ok;
  if (ok) { sent = free; lastOk = millis(); }
  xSemaphoreGive(mutex);
  // After the state update: applying settings may call UPLOAD_configure.
  if (ok) REMOTE_uploaded(response);
}
