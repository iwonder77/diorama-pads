#include "App.h"
#include "Debug.h"
#include "Spotlight.h"

bool App::setup() {
  spotlight::init();
  spotlight::allOff();

  if (!mpr121_.begin()) {
    DEBUG_PRINT("MPR121 not found, check wiring");
    return false;
  }

  delay(1000);

  mpr121_.verifyRegisters();

  if (state_ == config::AppState::DEBUG) {
    DEBUG_PRINTLN("=== FULL ELECTRODE READINGS ===");
    DEBUG_PRINTLN("Electrode, Filtered, Baseline, Delta");
  }
  return true;
}

void App::loopOnce() {
  switch (state_) {
  case config::AppState::DEBUG:
    runDebug();
    break;
  case config::AppState::RUN:
    run();
    break;
  case config::AppState::ERROR_RECOVERY:
    // TODO: implement recover() method
    break;
  default:
    break;
  }
}

void App::runDebug() {
  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    mpr121_.dumpCapData(i);
  }
  DEBUG_PRINTLN();
  delay(10);
}

// NOTE: touched() is polled every pass so each pad is edge-detected on its
// own, which lets several spotlights be on at once with independent timers
void App::run() {
  curr_touched_ = mpr121_.touched();
  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    if ((curr_touched_ & _BV(i)) && !(last_touched_ & _BV(i))) {
      // new touch (touched now, not touched last pass): turn the spotlight on
      // and start (or restart) its on-period timer
      spotlight::on(i);
      spotlights_on_at_[i] = millis();
      spotlight_on_[i] = true;
    }
    if (spotlight_on_[i] && millis() - spotlights_on_at_[i] >
                                config::spotlight::SPOTLIGHT_ON_PERIOD_MS) {
      // on-period elapsed: turn off and clear the timestamp, even if the pad
      // is still held (a new touch is required to relight it)
      spotlight::off(i);
      spotlight_on_[i] = false;
      spotlights_on_at_[i] = 0;
    }
  }
  last_touched_ = curr_touched_;

  // short pause between sensor polls
  delay(10);
}
