# Diorama Touch Pads

https://github.com/user-attachments/assets/15386e79-dac8-465f-aa9c-71bdd68313ec

Capacitive touch firmware for the diorama in the **Rise of the Giants** exhibit
at Thanksgiving Point's Museum of Ancient Life.

## Overview

Three touch pads sit in front of the diorama, one each for the **Allosaurus**,
the **Brachiosaurus**, and the **Conifer**. When a visitor touches a pad, the
matching spotlight in the diorama turns on for 5 seconds and then turns off.
Each pad works on its own, so several spotlights can be lit at once.

The pads sense touch through a 1/4" acrylic cover with graphics to depict the touch area.
A touch through that much material requires configuration of the MPR121
touch controller at the register level, to allow touch events to be decided by our own firmware (see
[Design notes](#design-notes-sensing-touch-through-a-thick-overlay)).

## Hardware

| Part                                                                                     | Role                                                                         |
| ---------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------- |
| [SparkFun Pro Micro ESP32-C3](https://www.sparkfun.com/sparkfun-pro-micro-esp32-c3.html) | Main controller                                                              |
| [Adafruit MPR121](https://www.adafruit.com/product/1982)                                 | 12-channel capacitive touch controller (3 channels used), I2C address `0x5A` |
| Solid-state relays (×3)                                                                  | Optically isolated switching of mains power to each spotlight's driver       |
| AC-DC constant-current LED drivers (×3)                                                  | Power the spotlight LEDs                                                     |
| Touch pads (×3)                                                                          | Custom-built; layer stack below                                              |

**Touch pad layer stack** (top to bottom, per the schematic):

1. 1/4" acrylic (what visitors touch)
2. Copper tape: the sensing electrode, wired to an MPR121 input
3. 3D-printed PLA puck
4. Copper tape, tied to ground

### Schematic

![Diorama schematic](docs/Diorama.jpg)

[PDF version](docs/Diorama.pdf) (KiCad 9, rev Jan 2026)

> **NOTE:** The schematic still shows the DY-HV20T audio module, the speaker,
> and the BUSY line on GPIO4. These were removed from the exhibit and the
> current firmware does not use them (see [History](#history)).

## Pinout

These match `src/Config.h` and the schematic.

| Signal                           | ESP32-C3 GPIO | MPR121 electrode | Notes                                                |
| -------------------------------- | ------------- | ---------------- | ---------------------------------------------------- |
| Allosaurus spotlight (SSR U5)    | 7             | 0                |                                                      |
| Brachiosaurus spotlight (SSR U4) | 10            | 1                | `LED_BUILTIN` on this board                          |
| Conifer spotlight (SSR U3)       | 8             | 2                | ESP32-C3 strapping pin                               |
| I2C SDA                          | 5             | —                | Board default; `Wire.begin()` takes no pin arguments |
| I2C SCL                          | 6             | —                | Board default                                        |

Spotlight index `i`, MPR121 electrode `i`, and `SPOTLIGHT_PINS[i]` all refer to
the same diorama element.

## Architecture

```mermaid
flowchart LR
    A[MPR121<br/>filtered + baseline] -->|I2C| B[delta =<br/>filtered − baseline]
    B --> C[EMA smoothing<br/>α = 0.4]
    C --> D[Hysteresis +<br/>debounce]
    D --> E[Rising edge<br/>per pad]
    E --> F[Spotlight on,<br/>5 s timer]
    F --> G[SSR → LED driver]
```

- **`diorama-pads.ino`**: Bring-up only. It starts Serial and I2C (with an
  explicit bus timeout) and sets up the ESP32 task watchdog. It then calls
  `App::setup()`, retrying up to 10 times. If every attempt fails, it stops
  feeding the watchdog on purpose so the board reboots and tries again,
  rather than sitting dark. `loop()` feeds the watchdog, calls
  `App::loopOnce()`, and yields one FreeRTOS tick.
- **`App`** (`src/App.h/.cpp`): A small state machine. The starting mode is
  chosen at compile time. All timing is non-blocking and based on `millis()`.
  - `RUN` is the production behavior. On a new touch it turns that pad's
    spotlight on and starts a 5 s timer, tracked separately for each pad and
    safe across `millis()` rollover. It also health-checks the MPR121 once a
    second.
  - `ERROR_RECOVERY` is entered from `RUN` after three failed health checks
    in a row. It turns all spotlights off and re-initializes the MPR121 every
    2 s until that succeeds, then returns to `RUN`.
  - `DEBUG` prints raw sensor data for tuning (see [Tuning](#tuning)).
- **`MPR121`** (`src/MPR121.h/.cpp`): The touch-controller driver, adapted
  from [Adafruit's MPR121 library](https://github.com/adafruit/Adafruit_MPR121).
  `begin()` soft-resets the chip and writes the
  filter, charge, and baseline-tracking registers. Every write goes through
  STOP mode, because the datasheet (§5.1) only allows writes there.
  `touched()` reads filtered and baseline data and returns a bitmask of
  touched pads from the software detector. `isRunning()` is the health check:
  it reads back the electrode configuration register (ECR) and compares it
  with the value recorded when `begin()` entered run mode. A chip reset puts
  the MPR121 back in STOP mode, and a failed I2C read won't return the
  run-mode value either.
- **`spotlight`** (`src/Spotlight.h`): Small free functions (`init`, `on`,
  `off`, `allOff`) that drive the SSR control pins, with bounds checks.
- **`Debug.h`** (`src/Debug.h`): `DEBUG_PRINT` / `DEBUG_PRINTLN` macros
  used for all Serial output. Set `DEBUG_LEVEL` to `0` to compile the
  output out.
- **`config`** (`src/Config.h`): Every tunable constant, including the MPR121
  register values. Each register value is built from named bit fields, with
  references to datasheet sections.

## Design notes: sensing touch through a thick overlay

**Problem.** Through the overlay, a touch moved the MPR121's filtered reading
by only about 30 counts (as measured during development and noted in
`Config.h`). The MPR121's default baseline tracking treats a small, steady
drop like that as environmental drift. It pulls the baseline down to meet the
reading, so the touch disappears.

**Fix 1: slow down falling-baseline tracking.** Following the datasheet (§5.5)
and NXP application note AN3891, the falling-direction registers are set so
the baseline barely moves while a reading is below it: `MHDF = 4`,
`NHDF = 1`, `NCLF = 144`, `FDLF = 6`. Rising-direction tracking stays fast,
so the baseline still recovers quickly once a hand is lifted.

**Fix 2: decide touches in firmware.** The chip's own touch-status bits are not
used to trigger spotlights. For each pad, `MPR121::touched()`:

1. computes `delta = filtered − baseline`,
2. smooths it with an exponential moving average (`ALPHA = 0.4`),
3. applies hysteresis: touch below `−25`, release above `−15`,
4. requires `DEBOUNCE_COUNT = 5` consecutive samples to change state.

Hysteresis and debouncing stop flicker near the threshold. Separate touch and
release thresholds let a touch latch cleanly even with a small signal.

**Auto-configuration is enabled.** `begin()` is called with its default
`autoconfig = true`. The MPR121 measures each electrode when it enters run
mode and picks a charge current and charge time for it, replacing the global
`CDC_GLOBAL` / `CDT_GLOBAL` values. Auto-reconfiguration (ARE) is also on. The
`ACE = 0` / `ARE = 0` constants in `Config.h` apply only when `begin()` is
called with `autoconfig = false`.

**Reliability.**

- A task watchdog reboots the board if `loop()` stops running.
- A failed sensor setup is retried and then turned into a reboot, so the
  exhibit never just sits dark.
- The touch controller is health-checked while running. If it resets or drops
  off the I2C bus, the spotlights turn off and the firmware re-initializes it
  in the background, with no power cycle needed.
- Every I2C transaction has an explicit timeout.
- All spotlights are turned off at startup.
- Every spotlight has a hard 5 s on-time.

## Deployment

**Toolchain:** [`arduino-cli`](https://arduino.github.io/arduino-cli/), the
`esp32:esp32` core, and the **Adafruit BusIO** library. The Adafruit MPR121
library is _not_ required. The board FQBN is set in `sketch.yaml`.

```bash
arduino-cli core install esp32:esp32
arduino-cli lib install "Adafruit BusIO"

# from the repo root
arduino-cli compile .
arduino-cli upload -p <port> .
arduino-cli monitor -p <port> -c baudrate=115200
```

- **Build mode:** production builds must use `RUN`, set in
  `diorama-pads.ino`: `App app = App(config::AppState::RUN);`.
- **Upload quirk:** the ESP32-C3 uploads over native USB. If the port doesn't
  appear or the upload fails, put the board into download mode: hold
  **BOOT**, press and release **RESET**, then release **BOOT**.
- **Variants:** a single build. There are no per-installation settings.

## Tuning

Set the mode to `DEBUG` in `diorama-pads.ino`, flash, and open a serial
monitor at 115200 baud. Serial output needs `DEBUG_LEVEL` of 1 or more, the
default in `src/Debug.h`. In `DEBUG` mode the spotlights stay off, and every
~10 ms the firmware prints one CSV line per pad:

```
electrode,filtered,baseline,smoothed_delta
```

Touch each pad through the acrylic and watch `smoothed_delta` go negative.
The main settings in `src/Config.h`:

| Constant                        | Effect                                                 |
| ------------------------------- | ------------------------------------------------------ |
| `DELTA_TOUCH_THRESHOLD` (−25)   | More negative = less sensitive                         |
| `DELTA_RELEASE_THRESHOLD` (−15) | Must stay above the touch threshold to keep hysteresis |
| `DEBOUNCE_COUNT` (5)            | Higher = slower but steadier response                  |
| `POLL_PERIOD_MS` (10)           | Gap between sensor polls. Debounce counts polls        |
| `ALPHA` (0.4)                   | Lower = smoother but slower response                   |
| `SPOTLIGHT_ON_PERIOD_MS` (5000) | How long a spotlight stays on                          |

Change the register-level baseline settings (`MHDF`…`FDLR`) only alongside the
datasheet and AN3891.

Switch back to `RUN` before deploying.

## Maintenance

### What "working" looks like

- All spotlights are off when no one is touching a pad.
- Touching a pad turns on its spotlight right away. The light stays on for
  about 5 seconds and then turns off by itself, **even if the hand stays on
  the pad**. To light it again, lift the hand and touch again. Touching again
  while the light is on restarts the 5 seconds.
- Pads are independent: touching two pads lights two spotlights.
- After power-up, the pads start responding within a few seconds.

### Troubleshooting

Start at the top of each list. The first steps need no laptop.

**All pads do nothing**

1. Check that the controller has power and that its USB or power cable is
   seated.
2. Check the cable between the controller and the MPR121 touch board (four
   wires: power, ground, SDA, SCL).
3. Power-cycle the controller: unplug it for 10 seconds, then plug it back in.
   Keep hands off the pads for a few seconds while it starts up, because the
   sensor calibrates at power-up.
4. With a laptop: open a serial monitor at 115200 baud. If it prints
   `Recovery: MPR121 not responding` (while running) or `I2C Fail` /
   `App setup failed` (at startup) over and over, the controller can't reach
   the touch board, so recheck the wiring from step 2.

> **NOTE:** Losing the touch board recovers on its own once the connection is
> back. If it drops out _while running_, the controller turns all spotlights
> off and retries every 2 seconds, and the pads work again without a power
> cycle. If it fails _at startup_, the controller reboots and tries again. So
> after reseating a cable in step 2, wait a few seconds before power-cycling.

**One pad does nothing, but the others work**

1. Look at the spotlight. Its LED, driver, or relay may be the problem rather
   than the pad. If you can, swap in a known-good lamp.
2. Check the pad's wire to the MPR121 board and its solder joint on the copper
   tape.
3. Make sure nothing is resting on the pad and the acrylic is dry.
4. Power-cycle the controller so the sensor recalibrates.
5. With a laptop: use `DEBUG` mode (see [Tuning](#tuning)). If that pad's
   `smoothed_delta` doesn't move when you touch it, the problem is in the pad
   or its wiring.

**A spotlight stays on**

The firmware always turns a spotlight off after 5 seconds, and a reboot turns
every spotlight off. A light that stays on for longer is almost certainly a
**relay (SSR) that has failed closed**, or a wiring fault on the mains side,
not the firmware. **Mains voltage is present.** Isolate power before working
on the relays or drivers.

**A spotlight turns on by itself**

Look for something touching or resting on the pad, moisture on the acrylic, or
something metal placed near the pads. Power-cycle to recalibrate. If it keeps
happening, the thresholds may need tuning (see [Tuning](#tuning)).

## History

The first version also played audio through a DY-HV20T module, controlled
over UART, when a pad was touched. The audio system was later removed to simplify
the exhibit. That version is preserved at tag
[`v1.0-audio-system`](../../tree/v1.0-audio-system).
