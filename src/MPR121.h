#pragma once
/**
 * MPR121.h
 *
 * Driver for the NXP MPR121 capacitive touch controller, adapted from
 * Adafruit's MPR121 library and built on Adafruit BusIO.
 * - begin() writes the filter, charge, and baseline-tracking registers from
 *   Config.h, tuned for sensing through a thick acrylic overlay
 * - touched() runs software touch detection (EMA-smoothed delta with
 *   hysteresis and debounce) instead of using the chip's touch-status bits
 */

#include <Adafruit_BusIO_Register.h>
#include <Adafruit_I2CDevice.h>
#include <Arduino.h>

#include "Config.h"

// =============================================
// MPR121 Register Map (see datasheet for more)
// =============================================
enum {
  // --- Electrode Touch Status Registers ---
  MPR121_TOUCHSTATUS_L = 0x00,
  MPR121_TOUCHSTATUS_H = 0x01,

  // --- Initial Filtered Data Registers ---
  MPR121_FILTDATA_0L = 0x04, // 8 least-significant bits of electrode 0
  MPR121_FILTDATA_0H = 0x05, // 2 most-significant bits of electrode 0

  // --- Initial Baseline Data Register ---
  MPR121_BASELINE_0 = 0x1E,

  // --- Baseline Tracking Registers ---
  // RISING (filtered > baseline)
  MPR121_MHDR = 0x2B,
  MPR121_NHDR = 0x2C,
  MPR121_NCLR = 0x2D,
  MPR121_FDLR = 0x2E,
  // FALLING (filtered < baseline)
  MPR121_MHDF = 0x2F,
  MPR121_NHDF = 0x30,
  MPR121_NCLF = 0x31,
  MPR121_FDLF = 0x32,
  // TOUCHED
  MPR121_NHDT = 0x33,
  MPR121_NCLT = 0x34,
  MPR121_FDLT = 0x35,

  // --- Initial Touch/Release Threshold Registers ---
  MPR121_TOUCHTH_0 = 0x41,
  MPR121_RELEASETH_0 = 0x42,

  // --- Debounce Register ---
  MPR121_DEBOUNCE = 0x5B,

  // --- Filter + Global CDC/CDT Configuration Registers ---
  MPR121_CONFIG1 = 0x5C, // FFI + global CDC
  MPR121_CONFIG2 = 0x5D, // CDT + SFI + ESI
  MPR121_ECR =
      0x5E, // electrode configuration register (for STOP/RUN Mode activation)

  // --- Individual Electrode CDC (one register per electrode) ---
  MPR121_CHARGECURR_0 = 0x5F, // through 0x6A for electrodes 0-11

  // --- Individual Electrode CDT (packed, 2 electrodes per register) ---
  MPR121_CHARGETIME_1 = 0x6C, // through 0x71 for electrodes 0-11

  // --- Auto-configuration Registers ---
  MPR121_AUTOCONFIG0 = 0x7B,
  MPR121_AUTOCONFIG1 = 0x7C,
  MPR121_UPLIMIT = 0x7D,
  MPR121_LOWLIMIT = 0x7E,
  MPR121_TARGETLIMIT = 0x7F,

  // --- Soft reset register ---
  MPR121_SOFTRESET = 0x80,
};

// =============================================
// MPR121 chip constants (see datasheet)
// =============================================
constexpr uint8_t MPR121_ELECTRODE_COUNT = 12;
constexpr uint8_t MPR121_SOFTRESET_CMD = 0x63; // write to SOFTRESET to reset
constexpr uint8_t MPR121_CONFIG2_RESET_VALUE = 0x24; // CONFIG2 after reset
constexpr uint8_t MPR121_ECR_STOP = 0x00; // ECR value that enters STOP mode
// GPIO registers (0x73-0x7A) can be written without entering STOP mode
constexpr uint8_t MPR121_GPIO_FIRST = 0x73;
constexpr uint8_t MPR121_GPIO_LAST = 0x7A;

static_assert(config::touch::NUM_ELECTRODES <= MPR121_ELECTRODE_COUNT,
              "MPR121 has only 12 electrodes");

class MPR121 {
public:
  MPR121() = default;
  // owns an I2C device handle; copying would duplicate ownership
  MPR121(const MPR121 &) = delete;
  MPR121 &operator=(const MPR121 &) = delete;

  /**
   * @brief Soft-reset the MPR121, write every configuration register, and
   * enter run mode. Blocks ~1 s at the end to let auto-configuration finish.
   * Also clears the software touch-detection state, so it is safe to call
   * again to re-initialize after a failure.
   *
   * @param i2c_addr I2C address of the MPR121
   * @param wire I2C bus the MPR121 is on
   * @param touch_threshold chip touch threshold, written to every electrode
   * @param release_threshold chip release threshold, written to every
   * electrode
   * @param autoconfig true enables auto-configuration and
   * auto-reconfiguration of per-electrode charge current/time
   * @return false if the device does not respond or the soft reset fails
   */
  bool begin(uint8_t i2c_addr = config::touch::MPR121_I2C_ADDR,
             TwoWire *wire = &Wire,
             uint8_t touch_threshold = config::touch::TOUCH_THRESHOLD,
             uint8_t release_threshold = config::touch::RELEASE_THRESHOLD,
             bool autoconfig = true);

  /**
   * @brief Health check: read back the ECR register and compare it with the
   * value recorded when begin() last entered run mode.
   *
   * @return false if the chip has reset (back in STOP mode) or I2C failed
   */
  bool isRunning() const;

  /**
   * @brief Read an electrode's 10-bit filtered data.
   *
   * @param electrode electrode number (0-11)
   * @return filtered value, or 0 if the electrode number is out of range
   */
  uint16_t filteredData(uint8_t electrode) const;

  /**
   * @brief Read an electrode's baseline, scaled to the 10-bit filtered range.
   *
   * @param electrode electrode number (0-11)
   * @return baseline value, or 0 if the electrode number is out of range
   */
  uint16_t baselineData(uint8_t electrode) const;

  /**
   * @brief Read one 8-bit register.
   *
   * @param reg register address
   * @return register value
   */
  uint8_t readRegister8(uint8_t reg) const;

  /**
   * @brief Write one 8-bit register. The chip only accepts most writes in
   * STOP mode, so this enters STOP mode and restores the previous ECR value
   * around the write when needed.
   *
   * @param reg register address
   * @param value value to write
   */
  void writeRegister(uint8_t reg, uint8_t value);

  /**
   * @brief Set the chip's touch and release thresholds on all 12 electrodes.
   *
   * @param touch touch threshold
   * @param release release threshold
   */
  void setThresholds(uint8_t touch, uint8_t release);

  /**
   * @brief Configure the auto-configuration registers. Takes effect on the
   * next STOP to RUN transition.
   *
   * @param autoconfig true enables auto-configuration and
   * auto-reconfiguration with the limits from Config.h
   */
  void setAutoconfig(bool autoconfig);

  /**
   * @brief Run software touch detection on every enabled electrode: EMA-
   * smoothed (filtered - baseline) delta with hysteresis and debounce.
   *
   * @return bitmask of touched electrodes (bit i = electrode i)
   */
  uint16_t touched();

  /**
   * @brief Print the key configuration registers over Serial.
   */
  void verifyRegisters() const;

  /**
   * @brief Update one electrode's smoothed delta and print it over Serial as
   * CSV: electrode, filtered, baseline, smoothed delta.
   *
   * @param electrode electrode number (must be < NUM_ELECTRODES)
   */
  void dumpCapData(uint8_t electrode);

  /**
   * @brief Print every electrode's charge current (CDC) and charge time
   * (CDT) over Serial.
   */
  void dumpCDCandCDTRegisters() const;

private:
  Adafruit_I2CDevice *i2c_dev_ = nullptr;
  uint8_t run_ecr_ = 0; // ECR read back after entering run mode in begin()

  float smooth_delta_[config::touch::NUM_ELECTRODES] = {0.0f};
  uint8_t touch_debounce_count_[config::touch::NUM_ELECTRODES] = {0};
  uint8_t release_debounce_count_[config::touch::NUM_ELECTRODES] = {0};
  bool is_touched_[config::touch::NUM_ELECTRODES] = {false};
};
