#include <esp_task_wdt.h>
#include <Wire.h>

#include "src/App.h"
#include "src/Config.h"
#include "src/Debug.h"

App app = App(config::AppState::RUN);

// Task Watchdog Timer Configuration Struct
esp_task_wdt_config_t twdt_config = {
  .timeout_ms = config::WATCHDOG_TIMEOUT_MS,
  .idle_core_mask = (1 << 0),  // ESP32-C3 has only one core
  .trigger_panic = true
};

void setup() {
  Serial.begin(115200);
  Wire.begin();
  // bound every I2C transaction so a wedged bus can't stall the main loop
  Wire.setTimeOut(config::I2C_TIMEOUT_MS);
  delay(100);

  // initialize the Task Watchdog
  // (TWDT is a hardware-backed timer tied to a specific FreeRTOS task)
  esp_task_wdt_init(&twdt_config);
  // add/register task for watchdog to monitor
  // in Arduino ESP32 environment, our `loop()` runs inside the FreeRTOS task named `loopTask`
  // register it here with the following
  esp_task_wdt_add(NULL);

  uint8_t attempts = 0;

  while (attempts < config::MAX_RETRY_ATTEMPTS) {
    if (app.setup()) {
      break;  // success
    }

    DEBUG_PRINTLN("App setup failed; retrying...");
    attempts++;

    // feed watchdog during retry events
    esp_task_wdt_reset();
    delay(100);
  }

  if (attempts == config::MAX_RETRY_ATTEMPTS) {
    DEBUG_PRINTLN("App setup failed, check wiring...");
    DEBUG_PRINTLN("Letting watchdog reset.");
    while (1);  // intentionally enter infinite loop to let watchdog reset firmware
  }
}

void loop() {
  esp_task_wdt_reset();
  app.loopOnce();

  // NOTE: App's timing is non-blocking (millis()-based), so loop() would
  // otherwise spin without ever blocking. The Arduino core does not yield
  // between loop() calls, so give the FreeRTOS idle task a tick each pass
  vTaskDelay(config::LOOP_YIELD_TICKS);
}
