#pragma once
/**
 * Spotlight.h
 *
 * Free functions that drive the spotlight SSR control pins. Each pin switches
 * a solid-state relay feeding one spotlight's constant-current LED driver.
 * Pin assignments live in config::spotlight::SPOTLIGHT_PINS.
 */

#include <Arduino.h>

#include "Config.h"

namespace spotlight {
/**
 * @brief Configure every spotlight pin as an output, driven low (off).
 */
inline void init() {
  for (uint8_t i = 0; i < config::spotlight::SPOTLIGHT_COUNT; i++) {
    pinMode(config::spotlight::SPOTLIGHT_PINS[i], OUTPUT);
    digitalWrite(config::spotlight::SPOTLIGHT_PINS[i], LOW);
  }
}

/**
 * @brief Turn one spotlight on. Out-of-range indices are ignored.
 *
 * @param index spotlight index (matches the MPR121 electrode number)
 */
inline void on(uint8_t index) {
  if (index >= config::spotlight::SPOTLIGHT_COUNT) {
    return;
  }
  digitalWrite(config::spotlight::SPOTLIGHT_PINS[index], HIGH);
  return;
}

/**
 * @brief Turn one spotlight off. Out-of-range indices are ignored.
 *
 * @param index spotlight index (matches the MPR121 electrode number)
 */
inline void off(uint8_t index) {
  if (index >= config::spotlight::SPOTLIGHT_COUNT) {
    return;
  }
  digitalWrite(config::spotlight::SPOTLIGHT_PINS[index], LOW);
}

/**
 * @brief Turn every spotlight off.
 */
inline void allOff() {
  for (uint8_t i = 0; i < config::spotlight::SPOTLIGHT_COUNT; i++) {
    digitalWrite(config::spotlight::SPOTLIGHT_PINS[i], LOW);
  }
}
} // namespace spotlight
