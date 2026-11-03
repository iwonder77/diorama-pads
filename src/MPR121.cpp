#include "MPR121.h"
#include "Config.h"
#include "Debug.h"

bool MPR121::begin(uint8_t i2c_addr, TwoWire *wire, uint8_t touch_threshold,
                   uint8_t release_threshold, bool autoconfig) {
  // clear software detection state so a re-init (runtime recovery) starts
  // from scratch rather than from stale pre-failure readings
  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    smooth_delta_[i] = 0.0f;
    touch_debounce_count_[i] = 0;
    release_debounce_count_[i] = 0;
    is_touched_[i] = false;
  }

  if (i2c_dev_)
    delete i2c_dev_;
  i2c_dev_ = new Adafruit_I2CDevice(i2c_addr, wire);
  delay(10);

  if (!i2c_dev_->begin()) {
    DEBUG_PRINT(i2c_addr, HEX);
    DEBUG_PRINTLN(": I2C Fail");
    return false;
  }

  // reset all registers with a soft reset
  writeRegister(MPR121_SOFTRESET, MPR121_SOFTRESET_CMD);

  DEBUG_PRINTLN("Initial CDC and CDT Values:");
  dumpCDCandCDTRegisters();
  delay(10);

  // ------------ CRITICAL: Enter STOP mode before configuration ------------
  // DATASHEET specifically states in sec 5.1 that "register write operation can
  // only be done in Stop Mode"
  writeRegister(MPR121_ECR, MPR121_ECR_STOP);
  delay(10);
  // -------------------------------------------------------------------------

  uint8_t c = readRegister8(MPR121_CONFIG2);
  if (c != MPR121_CONFIG2_RESET_VALUE) {
    DEBUG_PRINT(i2c_addr, HEX);
    DEBUG_PRINTLN(": Reset Fail");
    return false;
  }

  setThresholds(touch_threshold, release_threshold);

  // ---------- CONFIG1 & CONFIG2 REGISTERS ----------
  writeRegister(MPR121_CONFIG1, config::touch::REG_CONFIG1);
  writeRegister(MPR121_CONFIG2, config::touch::REG_CONFIG2);
  // ----------------------------------------

  // ---------- BASELINE TRACKING REGISTERS ----------
  writeRegister(MPR121_MHDF, config::touch::MHDF);
  writeRegister(MPR121_NHDF, config::touch::NHDF);
  writeRegister(MPR121_NCLF, config::touch::NCLF);
  writeRegister(MPR121_FDLF, config::touch::FDLF);

  writeRegister(MPR121_MHDR, config::touch::MHDR);
  writeRegister(MPR121_NHDR, config::touch::NHDR);
  writeRegister(MPR121_NCLR, config::touch::NCLR);
  writeRegister(MPR121_FDLR, config::touch::FDLR);

  writeRegister(MPR121_NHDT, config::touch::NHDT);
  writeRegister(MPR121_NCLT, config::touch::NCLT);
  writeRegister(MPR121_FDLT, config::touch::FDLT);
  // ------------------------------------------------------

  // ---------- DEBOUNCE ----------
  writeRegister(MPR121_DEBOUNCE, config::touch::CHIP_DEBOUNCE);
  // ------------------------------

  // ---------- AUTOCONFIG ----------
  setAutoconfig(autoconfig);
  // --------------------------------

  // ---------- TRANSITION TO RUN Mode ----------
  writeRegister(MPR121_ECR, config::touch::REG_ECR_RUN);
  // remember the run-mode ECR value as read back from the chip, so
  // isRunning() compares against what the chip actually reports
  run_ecr_ = readRegister8(MPR121_ECR);
  // --------------------------------------------

  // auto-config triggers after transition to run mode (previous writeRegister()
  // line) if the `autoconfig` argument is true
  // give it some time to complete before outputting CDCx/CDTx values
  delay(1000);

  DEBUG_PRINTLN("New CDC and CDT Values:");
  dumpCDCandCDTRegisters();

  return true;
}

bool MPR121::isRunning() const {
  // a chip reset returns ECR to STOP mode (0x00), and a failed I2C read won't
  // return the run-mode value either
  return readRegister8(MPR121_ECR) == run_ecr_;
}

uint16_t MPR121::filteredData(uint8_t electrode) const {
  if (electrode >= MPR121_ELECTRODE_COUNT)
    return 0;
  uint8_t lsb =
      readRegister8(MPR121_FILTDATA_0L + 2 * electrode); // will return 8 bits
  uint8_t msb =
      readRegister8(MPR121_FILTDATA_0H + 2 * electrode); // will return 2 bits
  uint16_t filtered =
      ((uint16_t)(msb & 0x03) << 8) | lsb; // combined into 10-bit value
  return filtered;
}

uint16_t MPR121::baselineData(uint8_t electrode) const {
  if (electrode >= MPR121_ELECTRODE_COUNT)
    return 0;
  // read 8-bit baseline REGISTERS (these 8-bits actually represent the upper 8
  // bits of a 10-bit system)
  uint8_t baseline_raw = readRegister8(MPR121_BASELINE_0 + electrode);
  uint16_t baseline = baseline_raw
                      << 2; // left shift to match filtered data scale (10-bits)
  return (baseline);
}

uint8_t MPR121::readRegister8(uint8_t reg) const {
  Adafruit_BusIO_Register the_reg = Adafruit_BusIO_Register(i2c_dev_, reg, 1);

  return (the_reg.read());
}

void MPR121::writeRegister(uint8_t reg, uint8_t value) {
  // MPR121 must be put in Stop Mode to write to most registers
  bool stop_required = true;

  // first get the current set value of the MPR121_ECR register
  Adafruit_BusIO_Register ecr_reg =
      Adafruit_BusIO_Register(i2c_dev_, MPR121_ECR, 1);

  uint8_t ecr_backup = ecr_reg.read();
  if ((reg == MPR121_ECR) ||
      ((MPR121_GPIO_FIRST <= reg) && (reg <= MPR121_GPIO_LAST))) {
    stop_required = false;
  }

  if (stop_required) {
    // clear this register to set stop mode
    ecr_reg.write(MPR121_ECR_STOP);
  }

  Adafruit_BusIO_Register the_reg = Adafruit_BusIO_Register(i2c_dev_, reg, 1);
  the_reg.write(value);

  if (stop_required) {
    // write back the previous set ECR settings
    ecr_reg.write(ecr_backup);
  }
}

void MPR121::setThresholds(uint8_t touch, uint8_t release) {
  // set all thresholds (the same)
  for (uint8_t i = 0; i < MPR121_ELECTRODE_COUNT; i++) {
    writeRegister(MPR121_TOUCHTH_0 + 2 * i, touch);
    writeRegister(MPR121_RELEASETH_0 + 2 * i, release);
  }
}

void MPR121::setAutoconfig(bool autoconfig) {
  if (autoconfig) {
    // enable auto-reconfiguration and auto-configuration bits of
    // AUTOCONFIG0 register and write to them
    uint8_t are = 1;
    uint8_t ace = 1;
    uint8_t reg_autoconfig0_true = (config::touch::FFI << 6) |
                                   (config::touch::RETRY << 4) |
                                   (config::touch::BVA << 2) | (are << 1) | ace;

    writeRegister(MPR121_AUTOCONFIG0, reg_autoconfig0_true);

    writeRegister(MPR121_UPLIMIT, config::touch::USL);
    writeRegister(MPR121_TARGETLIMIT, config::touch::TL);
    writeRegister(MPR121_LOWLIMIT, config::touch::LSL);
    // note the autoconfiguration will take effect when we transition from
    // STOP -> RUN modes
  } else {
    writeRegister(MPR121_AUTOCONFIG0, config::touch::REG_AUTOCONFIG0);
  }
}

uint16_t MPR121::touched() {
  uint16_t touch_mask = 0;

  for (uint8_t i = 0; i < config::touch::NUM_ELECTRODES; i++) {
    uint16_t f = filteredData(i);
    uint16_t b = baselineData(i);
    int16_t d = (int16_t)f - (int16_t)b;

    // smoothen out delta readings with ema filter
    smooth_delta_[i] += config::touch::ALPHA * (d - smooth_delta_[i]);

    // --- TOUCH DETECTION (w/ hysteresis + debounce) ---
    if (!is_touched_[i]) {
      // candidate for touch detection
      if (smooth_delta_[i] < config::touch::DELTA_TOUCH_THRESHOLD) {
        if (++touch_debounce_count_[i] >= config::touch::DEBOUNCE_COUNT) {
          is_touched_[i] = true;         // mark electrode as touched
          release_debounce_count_[i] = 0; // start release counter at 0
        }
      } else {
        touch_debounce_count_[i] = 0; // reset touch counter
      }
    }
    // --- RELEASE DETECTION (also w/ hysteresis + debounce) ---
    else {
      // candidate for release detection (currently touched)
      if (smooth_delta_[i] > config::touch::DELTA_RELEASE_THRESHOLD) {
        if (++release_debounce_count_[i] >= config::touch::DEBOUNCE_COUNT) {
          is_touched_[i] = false;      // mark as untouched
          touch_debounce_count_[i] = 0; // start touch counter at 0
        }
      } else {
        release_debounce_count_[i] = 0; // reset release counter
      }
    }

    // build output bitmask
    if (is_touched_[i]) {
      touch_mask |= (1 << i);
    }
  }

  return touch_mask;
}

void MPR121::verifyRegisters() const {
  DEBUG_PRINTLN("\n======= REGISTER VERIFICATION =======");

  // Check if we're in RUN or STOP mode
  uint8_t ecr = readRegister8(MPR121_ECR);
  DEBUG_PRINT("ECR (0x5E): 0x");
  DEBUG_PRINT(ecr, HEX);
  DEBUG_PRINTLN(ecr == 0x00 ? " [STOP MODE]" : " [RUN MODE]");

  // CONFIG1
  uint8_t cfg1 = readRegister8(MPR121_CONFIG1);
  DEBUG_PRINT("CONFIG1 (0x5C): 0x");
  DEBUG_PRINT(cfg1, HEX);
  DEBUG_PRINT("  FFI=");
  DEBUG_PRINT((cfg1 >> 6) & 0x03);
  DEBUG_PRINT(", CDC_global=");
  DEBUG_PRINTLN(cfg1 & 0x3F);

  // CONFIG2
  uint8_t cfg2 = readRegister8(MPR121_CONFIG2);
  DEBUG_PRINT("CONFIG2 (0x5D): 0x");
  DEBUG_PRINT(cfg2, HEX);
  DEBUG_PRINT("  CDT_global=");
  DEBUG_PRINT((cfg2 >> 5) & 0x07);
  DEBUG_PRINT(", SFI=");
  DEBUG_PRINT((cfg2 >> 3) & 0x03);
  DEBUG_PRINT(", ESI=");
  DEBUG_PRINTLN(cfg2 & 0x07);

  // AUTOCONFIG0
  uint8_t ac0 = readRegister8(MPR121_AUTOCONFIG0);
  DEBUG_PRINT("AUTOCONFIG0 (0x7B): 0x");
  DEBUG_PRINT(ac0, HEX);
  DEBUG_PRINT("  ACE=");
  DEBUG_PRINT(ac0 & 0x01);
  DEBUG_PRINT(", ARE=");
  DEBUG_PRINTLN((ac0 >> 1) & 0x01);

  // Baseline tracking registers
  DEBUG_PRINT("MHDF (0x2F): ");
  DEBUG_PRINTLN(readRegister8(MPR121_MHDF), HEX);
  DEBUG_PRINT("NHDF (0x30): ");
  DEBUG_PRINTLN(readRegister8(MPR121_NHDF), HEX);
  DEBUG_PRINT("NCLF (0x31): ");
  DEBUG_PRINTLN(readRegister8(MPR121_NCLF), HEX);
  DEBUG_PRINT("FDLF (0x32): ");
  DEBUG_PRINTLN(readRegister8(MPR121_FDLF), HEX);

  // Individual CDC values
  DEBUG_PRINT("Individual CDC [E0-E2]: ");
  for (uint8_t i = 0; i < 3; i++) {
    DEBUG_PRINT(readRegister8(MPR121_CHARGECURR_0 + i));
    DEBUG_PRINT(" ");
  }
  DEBUG_PRINTLN();

  // Individual CDT values
  DEBUG_PRINT("Individual CDT [E0-E2]: ");
  uint8_t cdt01 = readRegister8(MPR121_CHARGETIME_1);
  uint8_t cdt23 = readRegister8(MPR121_CHARGETIME_1 + 1);
  DEBUG_PRINT(cdt01 & 0x07); // E0
  DEBUG_PRINT(" ");
  DEBUG_PRINT((cdt01 >> 4) & 0x07); // E1
  DEBUG_PRINT(" ");
  DEBUG_PRINT(cdt23 & 0x07); // E2
  DEBUG_PRINTLN();

  DEBUG_PRINTLN("======================================\n");
}

void MPR121::dumpCapData(uint8_t electrode) {
  if (electrode >= MPR121_ELECTRODE_COUNT)
    return;

  uint16_t f = filteredData(electrode);
  uint16_t b = baselineData(electrode);
  int16_t d = (int16_t)f - (int16_t)b;

  // smoothen out delta readings with ema filter
  smooth_delta_[electrode] +=
      config::touch::ALPHA * (d - smooth_delta_[electrode]);

  // print results
  DEBUG_PRINT(electrode);
  DEBUG_PRINT(",");
  DEBUG_PRINT(f);
  DEBUG_PRINT(",");
  DEBUG_PRINT(b);
  DEBUG_PRINT(",");
  DEBUG_PRINT(smooth_delta_[electrode]);
  DEBUG_PRINTLN();
}

void MPR121::dumpCDCandCDTRegisters() const {
  DEBUG_PRINTLN("ELECTRODE: 00 01 02 03 04 05 06 07 08 09 10 11");
  DEBUG_PRINTLN("           -- -- -- -- -- -- -- -- -- -- -- --");

  // CDC - Charge Discharge Current
  DEBUG_PRINT("CDC:       ");
  for (uint8_t i = 0; i < MPR121_ELECTRODE_COUNT; i++) {
    uint8_t reg = readRegister8(MPR121_CHARGECURR_0 + i);
    if (reg < 10)
      DEBUG_PRINT(" ");
    DEBUG_PRINT(reg);
    DEBUG_PRINT(" ");
  }
  DEBUG_PRINTLN();

  // CDT - Charge Discharge Time
  DEBUG_PRINT("CDT:       ");
  for (uint8_t i = 0; i < MPR121_ELECTRODE_COUNT / 2; i++) {
    // read CDT registers (6 total)
    uint8_t reg = readRegister8(MPR121_CHARGETIME_1 + i);
    uint8_t cdt_even = reg & 0b111; // even numbered electrode CDT -> bits[2:0]
    uint8_t cdt_odd =
        (reg >> 4) & 0b111; // odd numbered electrode CDT -> bits[6:4]
    if (cdt_even < 10)
      DEBUG_PRINT(" ");
    DEBUG_PRINT(cdt_even);
    DEBUG_PRINT(" ");
    if (cdt_odd < 10)
      DEBUG_PRINT(" ");
    DEBUG_PRINT(cdt_odd);
    DEBUG_PRINT(" ");
  }
  DEBUG_PRINTLN();
  DEBUG_PRINTLN("----------------------------------------");
  DEBUG_PRINTLN();
}
