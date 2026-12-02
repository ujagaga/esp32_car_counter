#include <Preferences.h>
#include <esp_system.h>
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
  // Boot number keeps each start line unique: the website drops repeated log lines.
  Preferences prefs;
  uint32_t boot = 0;
  if (prefs.begin("boot", false)) {
    boot = prefs.getUInt("n", 0) + 1;
    prefs.putUInt("n", boot);
    prefs.end();
  }
  LOG_printf("Car counter starting, boot %u, reset reason %d", (unsigned)boot, (int)esp_reset_reason());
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
