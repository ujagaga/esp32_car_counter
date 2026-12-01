#include "camera.h"
#include "counter.h"
#include "detect.h"
#include "http_client.h"
#include "http_server.h"
#include "logger.h"
#include "remote.h"
#include "uploader.h"
#include "wifi_connection.h"

void setup() {
  Serial.begin(115200);
  LOG_init();
  LOG_append("Car counter starting");
  COUNTER_init();
  CAM_Init();
  DETECT_init();
  HTTPC_init();
  UPLOAD_init();
  REMOTE_init();
  WIFIC_init();
  HTTPSRV_init();
}
void loop() {
  WIFIC_process();
  HTTPC_process();
  COUNTER_process();
  UPLOAD_process();
  REMOTE_process();
  delay(50);
}
