#pragma once
/**
 * App.h
 *
 * Top-level application: owns the MPR121 touch controller and coordinates
 * it with the spotlights.
 * - RUN: a new touch on pad i turns spotlight i on for a fixed period, and
 *   the MPR121 is health-checked periodically
 * - ERROR_RECOVERY: entered from RUN when the health check keeps failing;
 *   spotlights off, MPR121 re-initialized on a timer, back to RUN on success
 * - DEBUG: streams per-electrode sensor data over Serial for tuning
 */

#include <Arduino.h>

#include "Config.h"
#include "MPR121.h"

#ifndef _BV
#define _BV(bit) (1 << (bit))
#endif

// App indexes spotlight arrays by electrode number: one spotlight per pad
static_assert(config::touch::NUM_ELECTRODES ==
                  config::spotlight::SPOTLIGHT_COUNT,
              "each touch pad needs exactly one spotlight");

class App {
public:
  /**
   * @brief Construct the app in the given mode. Does not touch hardware.
   *
   * @param app_state RUN for production, DEBUG for sensor tuning output
   */
  App(config::AppState app_state = config::AppState::DEBUG)
      : state_(app_state) {}

  /**
   * @brief Initialize the spotlights (all off) and bring up the MPR121.
   *
   * @return true on success, false if the MPR121 could not be initialized
   */
  bool setup();

  /**
   * @brief Run one pass of the current mode. Call once per loop().
   */
  void loopOnce();

private:
  // print filtered/baseline/delta for each electrode
  void runDebug(uint32_t now_ms);
  // health-check the MPR121, edge-detect touches, and manage each
  // spotlight's on-period timer
  void run(uint32_t now_ms);
  // re-initialize the MPR121 on a timer; return to RUN on success
  void recover(uint32_t now_ms);
  // turn everything off, clear touch/spotlight state, enter ERROR_RECOVERY
  void enterRecovery(uint32_t now_ms);

  uint16_t last_touched_ = 0;
  uint16_t curr_touched_ = 0;

  // timestamps to track when spotlights first turn on
  uint32_t spotlights_on_at_[config::spotlight::SPOTLIGHT_COUNT] = {0};

  // boolean to track if a spotlight is on
  bool spotlight_on_[config::spotlight::SPOTLIGHT_COUNT] = {false};

  // end of the last sensor poll (see config::POLL_PERIOD_MS)
  uint32_t last_poll_ms_ = 0;

  // health check and recovery timing
  uint32_t last_health_check_ms_ = 0;
  uint8_t health_check_failures_ = 0;
  uint32_t last_recovery_attempt_ms_ = 0;

  config::AppState state_;
  MPR121 mpr121_;
};
