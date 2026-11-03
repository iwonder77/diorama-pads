#pragma once
/**
 * App.h
 *
 * Top-level application: owns the MPR121 touch controller and coordinates
 * it with the spotlights.
 * - RUN: a new touch on pad i turns spotlight i on for a fixed period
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
  void runDebug();
  // edge-detect touches and manage each spotlight's on-period timer
  void run();

  uint16_t last_touched_ = 0;
  uint16_t curr_touched_ = 0;

  // timestamps to track when spotlights first turn on
  uint32_t spotlights_on_at_[config::spotlight::SPOTLIGHT_COUNT] = {0};

  // boolean to track if a spotlight is on
  bool spotlight_on_[config::spotlight::SPOTLIGHT_COUNT] = {false};

  config::AppState state_;
  MPR121 mpr121_;
};
