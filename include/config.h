// All pin numbers, thresholds and trial counts live here.
#pragma once
#include <Arduino.h>

// ---------------------------------------------------------------- Pins
// Waveshare ESP32-S3-Zero. Do not use GPIO0/3/45/46 (strapping) or 19/20 (USB).
constexpr uint8_t CFG_PIN_LED = 21;     // onboard WS2812
constexpr uint8_t CFG_PIN_LDR_AO = 1;   // ADC1_CH0, LDR module analog out
constexpr uint8_t CFG_PIN_LDR_DO = 4;   // LDR module comparator out

// ---------------------------------------------------------------- LDR module facts
// Verified with raw mode on 2026-12-18, LED held against the LDR:
//  - AO stays at ~12 counts whether the LED is on or off, so this module has no
//    usable analog output. Only the digital trigger is available.
//  - DO is HIGH in the dark and LOW while the LED is on (active LOW).
#define CFG_LDR_HAS_AO 0                 // 1 = AO is wired and follows light
constexpr int8_t CFG_LDR_AO_LIGHT_DIR = 0;  // -1 = ADC falls with light, +1 = rises, 0 = unverified (either)
constexpr uint8_t CFG_LDR_DO_ACTIVE_LEVEL = LOW;  // DO level while light is detected

// ---------------------------------------------------------------- Serial
constexpr uint32_t CFG_SERIAL_BAUD = 115200;
constexpr uint32_t CFG_RAW_PERIOD_US = 1000;  // raw mode sample period (~1 kHz)

// ---------------------------------------------------------------- Blink aid ('b')
constexpr uint32_t CFG_BLINK_ON_MS = 400;
constexpr uint32_t CFG_BLINK_OFF_MS = 600;

// ---------------------------------------------------------------- LED flash colour
constexpr uint8_t CFG_LED_R = 255;
constexpr uint8_t CFG_LED_G = 255;
constexpr uint8_t CFG_LED_B = 255;

// ---------------------------------------------------------------- Trial counts
constexpr uint16_t CFG_CAL_TRIALS = 50;
constexpr uint16_t CFG_MEASURE_TRIALS = 100;
constexpr uint16_t CFG_MAX_TRIALS = 100;  // size of the result buffers

// ---------------------------------------------------------------- Trial timing
constexpr uint32_t CFG_SETTLE_TIMEOUT_MS = 3000;   // give up waiting for dark
constexpr uint32_t CFG_BASELINE_MS = 20;           // dark baseline sample window
constexpr uint32_t CFG_RANDOM_WAIT_MIN_MS = 300;
constexpr uint32_t CFG_RANDOM_WAIT_MAX_MS = 700;
constexpr uint32_t CFG_TRIGGER_TIMEOUT_US = 500000;  // no detection by then = miss
constexpr uint8_t CFG_PREFLASH_RETRIES = 3;  // re-settle if the baseline moved during the random wait

// ---------------------------------------------------------------- Dark settle detection
// Settled = the means of the last CFG_SETTLE_WINDOWS windows stay within a band.
constexpr uint32_t CFG_SETTLE_WINDOW_MS = 25;
constexpr uint8_t CFG_SETTLE_WINDOWS = 4;
constexpr float CFG_SETTLE_BAND_COUNTS = 15.0f;

// ---------------------------------------------------------------- Analog trigger
// Fires when a sample leaves the baseline by more than
// max(CFG_ANALOG_NOISE_MULT x noise, CFG_ANALOG_MIN_MARGIN) ADC counts.
constexpr float CFG_ANALOG_NOISE_MULT = 6.0f;
constexpr float CFG_ANALOG_MIN_MARGIN = 30.0f;
// Samples in a row that must be past the threshold; the first one is timestamped.
constexpr uint8_t CFG_ANALOG_CONFIRM_SAMPLES = 2;

// ---------------------------------------------------------------- Calibration acceptance
// The offset is stored only when the 50 trials agree with each other.
constexpr uint16_t CFG_CAL_MIN_VALID = 45;
constexpr float CFG_CAL_MAX_SD_US = 500.0f;
constexpr float CFG_CAL_MAX_SPREAD_US = 1500.0f;  // p95 - p5

// ---------------------------------------------------------------- Report
constexpr float CFG_HIST_BUCKET_MS = 2.0f;
constexpr uint8_t CFG_HIST_MAX_BUCKETS = 60;
constexpr uint8_t CFG_HIST_BAR_WIDTH = 50;
