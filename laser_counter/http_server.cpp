#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_http_server.h>
#include <time.h>
#include "config.h"
#include "counter.h"
#include "http_client.h"
#include "http_server.h"
#include "logger.h"
#include "sensors.h"
#include "ui_home_html.h"
#include "uploader.h"
#include "wifi_connection.h"

static httpd_handle_t commands = nullptr;

static esp_err_t text(httpd_req_t *req, const char *value) {
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, value, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t json(httpd_req_t *req, const String &value) {
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, value.c_str(), value.length());
}

static bool readBody(httpd_req_t *req, char *buf, size_t maxLen, size_t &received) {
  if (!req->content_len || req->content_len > maxLen) return false;
  received = 0;
  while (received < req->content_len) {
    int n = httpd_req_recv(req, buf + received, req->content_len - received);
    if (n <= 0) return false;
    received += n;
  }
  buf[received] = 0;
  return true;
}

static esp_err_t homeHandler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, home_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t settingsHandler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, settings_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t logsHandler(httpd_req_t *req) {
  char *buffer = (char *)malloc(LOG_CAPACITY);
  if (!buffer) return httpd_resp_send_500(req);
  LOG_get(buffer, LOG_CAPACITY);
  esp_err_t result = text(req, buffer);
  free(buffer);
  return result;
}

static esp_err_t infoHandler(httpd_req_t *req) {
  JsonDocument doc;
  doc["device"] = DEVICE_TYPE;
  doc["version"] = FIRMWARE_VERSION;
  doc["invalid_version"] = HTTPC_invalidVersion();
  doc["ota_busy"] = HTTPC_fwUpdateInProgress();
  doc["ota_pending"] = HTTPC_checkPending();
  doc["ota_found_version"] = HTTPC_foundVersion();
  doc["ota_status"] = HTTPC_updateStatus();
  doc["free_heap"] = ESP.getFreeHeap();
  bool aOk = false, bOk = false;
  SENSORS_health(aOk, bOk);
  char sensorInfo[48];
  snprintf(sensorInfo, sizeof(sensorInfo), "2x TOF400 (A:%s, B:%s)", aOk ? "ok" : "fail", bOk ? "ok" : "fail");
  doc["sensor"] = sensorInfo;
  time_t now = time(nullptr);
  char clock[24] = "not set";
  if (now >= 1704067200) strftime(clock, sizeof(clock), "%Y-%m-%d %H:%M:%S", gmtime(&now));
  doc["time"] = clock;
  String value;
  serializeJson(doc, value);
  return json(req, value);
}

static esp_err_t sensorsHandler(httpd_req_t *req) {
  if (req->method == HTTP_GET) return json(req, SENSORS_statusJson());
  char body[513];
  size_t received = 0;
  if (!readBody(req, body, 512, received))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON body up to 512 bytes");
  JsonDocument doc;
  if (deserializeJson(doc, body, received) || !doc.is<JsonObject>())
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON object");
  for (JsonPairConst item : doc.as<JsonObjectConst>()) {
    if (!item.value().is<int>() || !SENSORS_set(item.key().c_str(), item.value().as<int>()))
      return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid sensor setting");
  }
  return json(req, SENSORS_statusJson());
}

static esp_err_t wifiHandler(httpd_req_t *req) {
  if (req->method == HTTP_GET) return json(req, WIFIC_status());
  char body[513];
  size_t received = 0;
  if (!readBody(req, body, 512, received))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON body up to 512 bytes");
  JsonDocument doc;
  if (deserializeJson(doc, body, received) || !doc["mode"].is<String>() ||
      !doc["ssid"].is<String>() || !doc["password"].is<String>())
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected mode, ssid and password strings");
  if (!WIFIC_configure(doc["mode"].as<String>(), doc["ssid"].as<String>(), doc["password"].as<String>()))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid Wi-Fi settings or save failed");
  return text(req, "OK saved; reconnect using the new station address or setup AP");
}

static String countJson() {
  JsonDocument doc;
  doc["free"] = COUNTER_free();
  doc["capacity"] = COUNTER_capacity();
  JsonArray colors = doc["colors"].to<JsonArray>();
  for (int i = 0; i < 3; ++i) colors.add(COUNTER_color(i));
  String value;
  serializeJson(doc, value);
  return value;
}

static esp_err_t countHandler(httpd_req_t *req) {
  if (req->method == HTTP_GET) return json(req, countJson());
  char body[65];
  size_t received = 0;
  if (!readBody(req, body, 64, received))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON body up to 64 bytes");
  JsonDocument doc;
  if (deserializeJson(doc, body, received))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON");
  if (doc["capacity"].is<int>()) {
    if (!COUNTER_setCapacity(doc["capacity"].as<int>()))
      return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Spaces must be 1-99");
  } else if (doc["delta"].is<int>() && abs(doc["delta"].as<int>()) == 1) {
    COUNTER_adjust(doc["delta"].as<int>());
  } else if (doc["color"].is<int>() && doc["rgb"].is<uint32_t>()) {
    if (!COUNTER_setColor(doc["color"].as<int>(), doc["rgb"].as<uint32_t>()))
      return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected color 0-2 and rgb 0-0xFFFFFF");
  } else {
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected capacity, delta of 1 or -1, or color and rgb");
  }
  return json(req, countJson());
}

static esp_err_t uploadHandler(httpd_req_t *req) {
  if (req->method == HTTP_GET) return json(req, UPLOAD_status());
  char body[513];
  size_t received = 0;
  if (!readBody(req, body, 512, received))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected JSON body up to 512 bytes");
  JsonDocument doc;
  if (deserializeJson(doc, body, received) || !doc["url"].is<String>() || !doc["token"].is<String>())
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Expected url and token strings");
  if (!UPLOAD_configure(doc["url"].as<String>(), doc["token"].as<String>()))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "URL must start with https:// (or be empty to disable)");
  return json(req, UPLOAD_status());
}

static esp_err_t scanHandler(httpd_req_t *req) {
  String result = WIFIC_scan();
  if (result.isEmpty()) {
    httpd_resp_set_status(req, "503 Service Unavailable");
    return text(req, "Wi-Fi scan failed or busy; try again");
  }
  return json(req, result);
}

static esp_err_t otaHandler(httpd_req_t *req) {
  if (!HTTPC_requestCheck()) {
    httpd_resp_set_status(req, "409 Conflict");
    return text(req, "OTA requires station Wi-Fi; check may already be queued or busy");
  }
  httpd_resp_set_status(req, "202 Accepted");
  return text(req, "OK firmware check scheduled; see logs");
}

static void route(httpd_handle_t server, const char *uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t *)) {
  httpd_uri_t entry = {};
  entry.uri = uri;
  entry.method = method;
  entry.handler = handler;
  if (httpd_register_uri_handler(server, &entry) != ESP_OK) LOG_printf("ERR registering %s", uri);
}

void HTTPSRV_stop() {
  if (commands) { httpd_stop(commands); commands = nullptr; }
}

void HTTPSRV_init() {
  if (commands) return;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 16;
  config.stack_size = 8192;
  config.recv_wait_timeout = 3;
  config.send_wait_timeout = 3;
  config.lru_purge_enable = true;
  if (httpd_start(&commands, &config) == ESP_OK) {
    route(commands, "/", HTTP_GET, homeHandler);
    route(commands, "/settings", HTTP_GET, settingsHandler);
    route(commands, "/api/logs", HTTP_GET, logsHandler);
    route(commands, "/api/info", HTTP_GET, infoHandler);
    route(commands, "/api/sensors", HTTP_GET, sensorsHandler);
    route(commands, "/api/sensors", HTTP_POST, sensorsHandler);
    route(commands, "/api/wifi", HTTP_GET, wifiHandler);
    route(commands, "/api/wifi", HTTP_POST, wifiHandler);
    route(commands, "/api/wifi/scan", HTTP_GET, scanHandler);
    route(commands, "/api/ota", HTTP_POST, otaHandler);
    route(commands, "/api/count", HTTP_GET, countHandler);
    route(commands, "/api/count", HTTP_POST, countHandler);
    route(commands, "/api/upload", HTTP_GET, uploadHandler);
    route(commands, "/api/upload", HTTP_POST, uploadHandler);
  } else {
    LOG_append("ERR HTTP server startup failed");
  }
  LOG_append("HTTP UI on port 80");
}
