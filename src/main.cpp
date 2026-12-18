// Glass-to-glass video latency tester.
//
// The onboard WS2812 flashes in front of the camera; a light sensor on the
// goggle screen sees the flash arrive. Latency = detection time - LED-on time.
//
// Serial commands (single characters, 115200):
//   r  raw mode: stream t_us,adc,do at ~1 kHz, any key stops
//   c  calibration: LED held against the sensor, 50 trials, median stored in NVS
//   m  measure: 100 trials through camera + goggles, CSV + summary + histogram
//   t  toggle trigger source analog (AO) / digital (DO)
//   l  toggle the LED steady on/off (aiming aid)
//   b  blink the LED and report per blink whether the sensor saw it (placement
//      and trim-pot aid), any key stops
//   s  status, h/? help
#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif

#include "config.h"
#include "ldr_sensor.h"
#include "sensor.h"
#include "stats.h"

// ---- Sensor selection: swap the implementation here ---------------------
static LdrSensor s_ldr;
static LightSensor &sensor = s_ldr;

// ---- Persistent state ---------------------------------------------------
static Preferences prefs;
static int32_t s_offsetUs[2] = {-1, -1};  // per trigger source, -1 = not calibrated
static const char *const kOffsetKey[2] = {"offAo", "offDo"};

static bool s_ledSteady = false;
static float s_adcPeriodUs = 0;

static inline uint8_t srcIndex() { return (uint8_t)sensor.triggerSource(); }
static const char *srcName(TriggerSource s) {
  return s == TriggerSource::Analog ? "analog (AO)" : "digital (DO)";
}

// ---- LED ----------------------------------------------------------------
// neopixelWrite() blocks until the 24 bits are clocked out, so the timestamp
// taken right after it is the moment the LED changes.
static inline uint32_t ledOn() {
  neopixelWrite(CFG_PIN_LED, CFG_LED_R, CFG_LED_G, CFG_LED_B);
  return micros();
}
static inline void ledOff() { neopixelWrite(CFG_PIN_LED, 0, 0, 0); }

// ---- Serial helpers -----------------------------------------------------
static void drainInput(uint32_t settleMs = 50) {
  delay(settleMs);  // swallow a CR/LF that follows the command character
  while (Serial.available()) Serial.read();
}

static bool keyPressed() {
  if (!Serial.available()) return false;
  while (Serial.available()) Serial.read();
  return true;
}

// ---- One trial ----------------------------------------------------------
enum class TrialStatus : uint8_t { Ok, Miss, NoSettle, Early };

struct TrialResult {
  TrialStatus status = TrialStatus::Miss;
  uint32_t rawUs = 0;
};

static const char *statusName(TrialStatus s) {
  switch (s) {
    case TrialStatus::Ok: return "ok";
    case TrialStatus::Miss: return "miss";
    case TrialStatus::NoSettle: return "nosettle";
    case TrialStatus::Early: return "early";
  }
  return "?";
}

static TrialResult runTrial() {
  TrialResult r;
  Baseline base;

  for (uint8_t attempt = 0;; attempt++) {
    // 1. Sensor back at its dark level (settle-based, 3 s limit).
    if (!sensor.waitForDark(CFG_SETTLE_TIMEOUT_MS)) {
      r.status = TrialStatus::NoSettle;
      return r;
    }
    // 2. Dark baseline: mean and noise.
    base = sensor.readBaseline(CFG_BASELINE_MS);

    // 3. Random 300-700 ms so flashes are not locked to the frame rate.
    const uint32_t span = CFG_RANDOM_WAIT_MAX_MS - CFG_RANDOM_WAIT_MIN_MS;
    delay(CFG_RANDOM_WAIT_MIN_MS + esp_random() % span);
    delayMicroseconds(esp_random() % 1000);

    // The baseline must still hold, or the trigger would fire on drift.
    if (base.valid && sensor.atBaseline(base)) break;
    if (attempt + 1 >= CFG_PREFLASH_RETRIES) {
      r.status = TrialStatus::NoSettle;
      return r;
    }
  }

  // 4. LED on, t0 right after the write returns.
  sensor.arm(base);
  const uint32_t t0 = ledOn();

  // 5/6. Wait for the sensor, 500 ms limit.
  uint32_t t1 = 0;
  const TriggerResult tr = sensor.waitForTrigger(t0, CFG_TRIGGER_TIMEOUT_US, t1);
  ledOff();
  sensor.disarm();

  switch (tr) {
    case TriggerResult::Triggered:
      r.status = TrialStatus::Ok;
      r.rawUs = t1 - t0;
      break;
    case TriggerResult::Timeout:
      r.status = TrialStatus::Miss;
      break;
    case TriggerResult::Early:
      r.status = TrialStatus::Early;
      break;
  }
  return r;
}

// ---- Trial series -------------------------------------------------------
struct Series {
  float rawUs[CFG_MAX_TRIALS];
  uint16_t ok = 0, misses = 0, noSettle = 0, early = 0, attempted = 0;
  bool aborted = false;
};
static Series s_series;

// Runs `count` trials. offsetUs < 0 means "do not print a corrected column".
static void runSeries(uint16_t count, int32_t offsetUs, bool printCorrected) {
  s_series = Series();
  s_ledSteady = false;
  ledOff();
  drainInput();

  Serial.println(printCorrected ? "# index,raw_us,corrected_ms,status"
                                : "# index,raw_us,status");
  for (uint16_t i = 1; i <= count; i++) {
    if (keyPressed()) {
      s_series.aborted = true;
      break;
    }
    const TrialResult r = runTrial();
    s_series.attempted++;
    switch (r.status) {
      case TrialStatus::Ok: s_series.rawUs[s_series.ok++] = (float)r.rawUs; break;
      case TrialStatus::Miss: s_series.misses++; break;
      case TrialStatus::NoSettle: s_series.noSettle++; break;
      case TrialStatus::Early: s_series.early++; break;
    }

    if (r.status == TrialStatus::Ok) {
      if (printCorrected) {
        Serial.printf("%u,%lu,%.2f,ok\n", i, (unsigned long)r.rawUs,
                      ((float)r.rawUs - offsetUs) / 1000.0f);
      } else {
        Serial.printf("%u,%lu,ok\n", i, (unsigned long)r.rawUs);
      }
    } else {
      Serial.printf(printCorrected ? "%u,,,%s\n" : "%u,,%s\n", i, statusName(r.status));
    }
  }
  if (s_series.aborted) Serial.println("# aborted by key press");
}

// ---- Commands -----------------------------------------------------------
static void printStatus() {
  Serial.println();
  Serial.println("=== glass-to-glass latency tester ===");
  Serial.printf("sensor          : %s\n", sensor.name());
  Serial.printf("trigger source  : %s\n", srcName(sensor.triggerSource()));
  Serial.printf("pins            : LED=GPIO%u  AO=GPIO%u  DO=GPIO%u\n", CFG_PIN_LED,
                CFG_PIN_LDR_AO, CFG_PIN_LDR_DO);
  Serial.printf("config          : AO present=%d  AO light dir=%d  DO active=%s\n",
                (int)CFG_LDR_HAS_AO, (int)CFG_LDR_AO_LIGHT_DIR,
                CFG_LDR_DO_ACTIVE_LEVEL == LOW ? "LOW" : "HIGH");
  Serial.printf("ADC sample time : %.1f us (%.1f kHz)\n", s_adcPeriodUs,
                s_adcPeriodUs > 0 ? 1000.0f / s_adcPeriodUs : 0);
  for (uint8_t i = 0; i < 2; i++) {
    Serial.printf("offset %-9s: ", i == 0 ? "analog" : "digital");
    if (s_offsetUs[i] < 0) {
      Serial.println("not calibrated");
    } else {
      Serial.printf("%ld us\n", (long)s_offsetUs[i]);
    }
  }
  Serial.println("commands: r raw | c calibrate | m measure | t toggle trigger | "
                 "l LED on/off | b blink aid | s status | h help");
}

static void cmdRaw() {
  int a, d;
  drainInput();
  Serial.println("# raw mode, any key stops");
  Serial.println("# t_us,adc,do");
  const uint32_t start = micros();
  uint32_t next = start;
  for (;;) {
    if (keyPressed()) break;
    sensor.readRaw(a, d);
    Serial.printf("%lu,%d,%d\n", (unsigned long)(micros() - start), a, d);
    next += CFG_RAW_PERIOD_US;
    const int32_t wait = (int32_t)(next - micros());
    if (wait > 0) {
      delayMicroseconds(wait);
    } else {
      next = micros();  // fell behind (slow host), do not burst to catch up
    }
  }
  Serial.println("# raw mode stopped");
}

static void cmdToggleTrigger() {
  const TriggerSource next = sensor.triggerSource() == TriggerSource::Analog
                                 ? TriggerSource::Digital
                                 : TriggerSource::Analog;
  if (!sensor.supports(next)) {
    Serial.printf("trigger source %s is not available on this sensor\n", srcName(next));
    return;
  }
  sensor.setTriggerSource(next);
  prefs.putUChar("trig", (uint8_t)next);
  Serial.printf("trigger source: %s", srcName(next));
  if (s_offsetUs[srcIndex()] < 0) {
    Serial.println("  (not calibrated, run 'c')");
  } else {
    Serial.printf("  (offset %ld us)\n", (long)s_offsetUs[srcIndex()]);
  }
}

static void cmdCalibrate() {
  Serial.printf("\n# CALIBRATION: %u trials, trigger=%s, LED held against the sensor\n",
                CFG_CAL_TRIALS, srcName(sensor.triggerSource()));
  runSeries(CFG_CAL_TRIALS, -1, false);

  const Summary s = summarize(s_series.rawUs, s_series.ok);
  Serial.println("# --- calibration summary (raw us) ---");
  Serial.printf("# trials=%u ok=%u misses=%u nosettle=%u early=%u\n", s_series.attempted,
                s_series.ok, s_series.misses, s_series.noSettle, s_series.early);
  if (s.n > 0) {
    Serial.printf("# min=%.0f p5=%.0f median=%.0f mean=%.0f p95=%.0f max=%.0f sd=%.0f\n",
                  s.min, s.p05, s.median, s.mean, s.p95, s.max, s.sd);
  }

  const float spread = s.p95 - s.p05;
  const bool stable = !s_series.aborted && s.n >= CFG_CAL_MIN_VALID &&
                      s.sd <= CFG_CAL_MAX_SD_US && spread <= CFG_CAL_MAX_SPREAD_US;
  if (stable) {
    const int32_t offset = (int32_t)lroundf(s.median);
    s_offsetUs[srcIndex()] = offset;
    prefs.putInt(kOffsetKey[srcIndex()], offset);
    Serial.printf("# CAL RESULT: STABLE. offset=%ld us stored for trigger %s "
                  "(spread p5-p95 %.0f us, sd %.0f us)\n",
                  (long)offset, srcName(sensor.triggerSource()), spread, s.sd);
  } else {
    Serial.printf("# CAL RESULT: UNSTABLE, offset NOT stored. need ok>=%u, sd<=%.0f us, "
                  "p5-p95 spread<=%.0f us; got ok=%u sd=%.0f spread=%.0f\n",
                  CFG_CAL_MIN_VALID, CFG_CAL_MAX_SD_US, CFG_CAL_MAX_SPREAD_US,
                  (unsigned)s.n, s.sd, spread);
  }
}

static void cmdMeasure() {
  const bool calibrated = s_offsetUs[srcIndex()] >= 0;
  const int32_t offset = calibrated ? s_offsetUs[srcIndex()] : 0;
  Serial.printf("\n# MEASURE: %u trials, trigger=%s, offset=%ld us%s\n", CFG_MEASURE_TRIALS,
                srcName(sensor.triggerSource()), (long)offset,
                calibrated ? "" : " (NOT CALIBRATED)");
  runSeries(CFG_MEASURE_TRIALS, offset, true);

  // Offset-corrected latencies in ms.
  static float ms[CFG_MAX_TRIALS];
  for (uint16_t i = 0; i < s_series.ok; i++) ms[i] = (s_series.rawUs[i] - offset) / 1000.0f;
  const Summary s = summarize(ms, s_series.ok);

  Serial.println("# --- summary (offset-corrected latency, ms) ---");
  Serial.printf("# count=%u misses=%u nosettle=%u early=%u of %u trials\n", (unsigned)s.n,
                s_series.misses, s_series.noSettle, s_series.early, s_series.attempted);
  if (s.n > 0) {
    Serial.printf("# min=%.2f median=%.2f mean=%.2f p95=%.2f max=%.2f sd=%.2f\n", s.min,
                  s.median, s.mean, s.p95, s.max, s.sd);
    Serial.printf("# histogram, %.0f ms buckets:\n", CFG_HIST_BUCKET_MS);
    printHistogram(Serial, ms, s.n, CFG_HIST_BUCKET_MS, CFG_HIST_MAX_BUCKETS,
                   CFG_HIST_BAR_WIDTH, "ms");
  }
  if (!calibrated) {
    Serial.println("# NOTE: no calibration offset for this trigger source, values are raw.");
  }
  if (sensor.limitationWarning()) Serial.printf("# %s\n", sensor.limitationWarning());
}

static void cmdLed() {
  s_ledSteady = !s_ledSteady;
  if (s_ledSteady) {
    ledOn();
  } else {
    ledOff();
  }
  Serial.printf("LED steady %s\n", s_ledSteady ? "ON" : "OFF");
}

// Placement / trim-pot aid: blink slowly and say, for every blink, how much of
// the LED-on and LED-off phase the sensor reported light, and how long after
// LED-on it first did. Good placement = high on%, 0 off%.
static void cmdBlink() {
  s_ledSteady = false;
  ledOff();
  drainInput();
  Serial.printf("# blink aid: %lu ms on / %lu ms off, any key stops\n",
                (unsigned long)CFG_BLINK_ON_MS, (unsigned long)CFG_BLINK_OFF_MS);
  Serial.println("# cycle,light_pct_led_on,light_pct_led_off,first_light_ms");
  for (uint32_t cycle = 1;; cycle++) {
    uint32_t onLight = 0, onN = 0, offLight = 0, offN = 0;
    int32_t firstUs = -1;

    const uint32_t tOn = ledOn();
    while ((uint32_t)(micros() - tOn) < CFG_BLINK_ON_MS * 1000UL) {
      if (sensor.seesLight()) {
        if (firstUs < 0) firstUs = (int32_t)(micros() - tOn);
        onLight++;
      }
      onN++;
      delayMicroseconds(200);
    }
    ledOff();
    const uint32_t tOff = micros();
    while ((uint32_t)(micros() - tOff) < CFG_BLINK_OFF_MS * 1000UL) {
      if (sensor.seesLight()) offLight++;
      offN++;
      delayMicroseconds(200);
    }

    Serial.printf("%lu,%lu,%lu,", (unsigned long)cycle, (unsigned long)(100 * onLight / onN),
                  (unsigned long)(100 * offLight / offN));
    if (firstUs < 0) {
      Serial.println("none");
    } else {
      Serial.printf("%.1f\n", firstUs / 1000.0f);
    }
    if (keyPressed()) break;
  }
  Serial.println("# blink aid stopped");
}

// ---- Arduino entry points -----------------------------------------------
void setup() {
  Serial.begin(CFG_SERIAL_BAUD);
  ledOff();  // also initialises the RMT driver so the first flash is not slow
  sensor.begin();

  prefs.begin("lltest", false);
  for (uint8_t i = 0; i < 2; i++) s_offsetUs[i] = prefs.getInt(kOffsetKey[i], -1);
  const TriggerSource saved = (TriggerSource)prefs.getUChar("trig", 0);
  sensor.setTriggerSource(sensor.supports(saved) ? saved : TriggerSource::Digital);

  // How fast the analog polling loop really is.
  int a, d;
  const uint32_t t = micros();
  for (int i = 0; i < 2000; i++) sensor.readRaw(a, d);
  s_adcPeriodUs = (micros() - t) / 2000.0f;

  delay(1500);  // give the host time to open the USB CDC port
  printStatus();
}

void loop() {
  if (!Serial.available()) {
    delay(1);
    return;
  }
  const char c = (char)Serial.read();
  switch (c) {
    case 'r': cmdRaw(); break;
    case 'c': cmdCalibrate(); break;
    case 'm': cmdMeasure(); break;
    case 't': cmdToggleTrigger(); break;
    case 'l': cmdLed(); break;
    case 'b': cmdBlink(); break;
    case 's':
    case 'h':
    case '?': printStatus(); break;
    default: break;  // ignore CR/LF and anything else
  }
}
