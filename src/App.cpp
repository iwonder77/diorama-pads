#include "App.h"
#include "Debug.h"
#include "Spotlight.h"

bool App::setup() {
  spotlight::init();
  spotlight::allOff();

  if (!mpr121_.begin()) {
    DEBUG_PRINTLN("MPR121 not found, check wiring");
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
  const uint32_t now_ms = millis();

  switch (state_) {
  case config::AppState::DEBUG:
    runDebug(now_ms);
    break;
  case config::AppState::RUN:
    run(now_ms);
    break;
  case config::AppState::ERROR_RECOVERY:
    recover(now_ms);
    break;
  default:
    break;
  }
}

void App::runDebug(uint32_t now_ms) {
  if (now_ms - last_poll_ms_ < config::POLL_PERIOD_MS) {
    return;
  }

  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    mpr121_.dumpCapData(i);
  }
  DEBUG_PRINTLN();

  // NOTE: timestamp taken after the poll, so the gap between polls is
  // POLL_PERIOD_MS plus the poll itself (the same cadence as the old
  // delay(10) at the end of each pass)
  last_poll_ms_ = millis();
}

// NOTE: touched() is polled every pass so each pad is edge-detected on its
// own, which lets several spotlights be on at once with independent timers
void App::run(uint32_t now_ms) {
  if (now_ms - last_health_check_ms_ >= config::HEALTH_CHECK_PERIOD_MS) {
    last_health_check_ms_ = now_ms;
    if (mpr121_.isRunning()) {
      health_check_failures_ = 0;
    } else {
      if (health_check_failures_ < UINT8_MAX) {
        ++health_check_failures_;
      }
      DEBUG_PRINTLN("MPR121 health check failed");
      if (health_check_failures_ >= config::HEALTH_CHECK_FAILURE_LIMIT) {
        enterRecovery(now_ms);
        return;
      }
    }
  }

  if (now_ms - last_poll_ms_ < config::POLL_PERIOD_MS) {
    return;
  }

  curr_touched_ = mpr121_.touched();
  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    if ((curr_touched_ & _BV(i)) && !(last_touched_ & _BV(i))) {
      // new touch (touched now, not touched last pass): turn the spotlight on
      // and start (or restart) its on-period timer
      spotlight::on(i);
      spotlights_on_at_[i] = now_ms;
      spotlight_on_[i] = true;
    }
    if (spotlight_on_[i] &&
        now_ms - spotlights_on_at_[i] >
            config::spotlight::SPOTLIGHT_ON_PERIOD_MS) {
      // on-period elapsed: turn off and clear the timestamp, even if the pad
      // is still held (a new touch is required to relight it)
      spotlight::off(i);
      spotlight_on_[i] = false;
      spotlights_on_at_[i] = 0;
    }
  }
  last_touched_ = curr_touched_;

  // NOTE: timestamp taken after the poll, so the gap between polls is
  // POLL_PERIOD_MS plus the poll itself (the same cadence as the old
  // delay(10) at the end of each pass, which the debounce count assumes)
  last_poll_ms_ = millis();
}

void App::enterRecovery(uint32_t now_ms) {
  DEBUG_PRINTLN("MPR121 lost; spotlights off, entering recovery");

  // degrade to a known-safe output: everything off, no stale touch state
  spotlight::allOff();
  for (uint8_t i = 0; i < config::spotlight::SPOTLIGHT_COUNT; i++) {
    spotlight_on_[i] = false;
    spotlights_on_at_[i] = 0;
  }
  last_touched_ = 0;
  curr_touched_ = 0;
  health_check_failures_ = 0;

  // first re-init attempt happens one retry period from now
  last_recovery_attempt_ms_ = now_ms;
  state_ = config::AppState::ERROR_RECOVERY;
}

void App::recover(uint32_t now_ms) {
  if (now_ms - last_recovery_attempt_ms_ < config::RECOVERY_RETRY_PERIOD_MS) {
    return;
  }

  DEBUG_PRINTLN("Recovery: re-initializing MPR121...");
  // NOTE: begin() blocks for ~1 s on success (auto-configuration settling);
  // well inside the watchdog timeout, and only happens during recovery
  if (mpr121_.begin()) {
    DEBUG_PRINTLN("Recovery: MPR121 back online");
    last_health_check_ms_ = millis();
    state_ = config::AppState::RUN;
  } else {
    DEBUG_PRINTLN("Recovery: MPR121 not responding, will retry");
  }

  // measured after the attempt so a slow begin() doesn't shorten the wait
  last_recovery_attempt_ms_ = millis();
}
