#include "ldr_sensor.h"

#include <math.h>

#include "config.h"

// ---- DO edge interrupt -------------------------------------------------
static volatile bool s_fired = false;
static volatile uint32_t s_firedAtUs = 0;

static void IRAM_ATTR onDoActiveEdge() {
  if (!s_fired) {
    s_firedAtUs = micros();
    s_fired = true;
  }
}

static inline bool doActive() {
  return digitalRead(CFG_PIN_LDR_DO) == CFG_LDR_DO_ACTIVE_LEVEL;
}

// -----------------------------------------------------------------------
const char *LdrSensor::limitationWarning() const {
  return "WARNING: LDR response time (~10-50 ms) is comparable to the latency being "
         "measured, and the calibration offset only partly corrects it because the "
         "goggle screen is dimmer than the bare LED; treat absolute values as biased high.";
}

void LdrSensor::begin() {
  pinMode(CFG_PIN_LDR_DO, INPUT_PULLUP);  // LM393 output is open collector
  analogReadResolution(12);
  analogSetPinAttenuation(CFG_PIN_LDR_AO, ADC_11db);  // full 0..~3.1 V range
  analogRead(CFG_PIN_LDR_AO);  // first read configures the pin
}

bool LdrSensor::supports(TriggerSource src) const {
  if (src == TriggerSource::Analog) return CFG_LDR_HAS_AO;
  return true;
}

// Sample AO (and watch DO) as fast as possible for durationMs.
LdrSensor::Window LdrSensor::sampleWindow(uint32_t durationMs) {
  Window w;
  double sum = 0, sumSq = 0;
  uint32_t n = 0;
  const uint32_t start = micros();
  const uint32_t durationUs = durationMs * 1000UL;
  do {
#if CFG_LDR_HAS_AO
    const int v = analogRead(CFG_PIN_LDR_AO);
    sum += v;
    sumSq += (double)v * v;
#endif
    if (doActive()) w.doSeenActive = true;
    n++;
  } while ((uint32_t)(micros() - start) < durationUs);

#if CFG_LDR_HAS_AO
  w.mean = (float)(sum / n);
  const double var = sumSq / n - (sum / n) * (sum / n);
  w.sd = var > 0 ? (float)sqrt(var) : 0;
#else
  (void)sum;
  (void)sumSq;
#endif
  return w;
}

// An LDR creeps back to dark slowly, so wait until consecutive window means
// stop moving instead of using a fixed delay.
bool LdrSensor::waitForDark(uint32_t timeoutMs) {
  const bool needDigital = (src_ == TriggerSource::Digital) || !CFG_LDR_HAS_AO;
  float means[CFG_SETTLE_WINDOWS];
  uint8_t have = 0;
  uint8_t doIdleWindows = 0;
  const uint32_t start = millis();

  while ((uint32_t)(millis() - start) < timeoutMs) {
    const Window w = sampleWindow(CFG_SETTLE_WINDOW_MS);

    bool analogOk = true;
#if CFG_LDR_HAS_AO
    if (have < CFG_SETTLE_WINDOWS) {
      means[have++] = w.mean;
    } else {
      for (uint8_t i = 1; i < CFG_SETTLE_WINDOWS; i++) means[i - 1] = means[i];
      means[CFG_SETTLE_WINDOWS - 1] = w.mean;
    }
    if (have < CFG_SETTLE_WINDOWS) {
      analogOk = false;
    } else {
      float lo = means[0], hi = means[0];
      for (uint8_t i = 1; i < CFG_SETTLE_WINDOWS; i++) {
        lo = min(lo, means[i]);
        hi = max(hi, means[i]);
      }
      analogOk = (hi - lo) <= CFG_SETTLE_BAND_COUNTS;
    }
#else
    (void)means;
    (void)have;
#endif

    doIdleWindows = w.doSeenActive ? 0 : (uint8_t)min(doIdleWindows + 1, 255);
    const bool digitalOk = !needDigital || doIdleWindows >= CFG_SETTLE_WINDOWS;

    if (analogOk && digitalOk) return true;
  }
  return false;
}

Baseline LdrSensor::readBaseline(uint32_t durationMs) {
  const Window w = sampleWindow(durationMs);
  Baseline b;
  b.mean = w.mean;
  b.noise = w.sd;
  // In digital mode the comparator must be idle, or there is no edge to catch.
  b.valid = (src_ == TriggerSource::Digital) ? !w.doSeenActive : true;
  return b;
}

float LdrSensor::thresholdFor(const Baseline &base) const {
  return max(CFG_ANALOG_NOISE_MULT * base.noise, CFG_ANALOG_MIN_MARGIN);
}

bool LdrSensor::atBaseline(const Baseline &base) {
  if (src_ == TriggerSource::Digital) return !doActive();
#if CFG_LDR_HAS_AO
  long sum = 0;
  const int n = 16;
  for (int i = 0; i < n; i++) sum += analogRead(CFG_PIN_LDR_AO);
  return fabsf((float)sum / n - base.mean) <= thresholdFor(base);
#else
  return true;
#endif
}

void LdrSensor::arm(const Baseline &base) {
  armedMean_ = base.mean;
  armedThreshold_ = thresholdFor(base);
  if (src_ == TriggerSource::Digital) {
    s_fired = false;
    attachInterrupt(digitalPinToInterrupt(CFG_PIN_LDR_DO), onDoActiveEdge,
                    CFG_LDR_DO_ACTIVE_LEVEL == LOW ? FALLING : RISING);
  }
}

void LdrSensor::disarm() {
  if (src_ == TriggerSource::Digital) {
    detachInterrupt(digitalPinToInterrupt(CFG_PIN_LDR_DO));
  }
}

bool LdrSensor::beyond(float value) const {
  const float d = value - armedMean_;
  if (CFG_LDR_AO_LIGHT_DIR < 0) return d < -armedThreshold_;
  if (CFG_LDR_AO_LIGHT_DIR > 0) return d > armedThreshold_;
  return fabsf(d) > armedThreshold_;
}

TriggerResult LdrSensor::waitForTrigger(uint32_t t0Us, uint32_t timeoutUs,
                                        uint32_t &tTriggerUs) {
  if (src_ == TriggerSource::Digital) {
    // Timestamp is taken in the ISR; this loop only waits for it.
    for (;;) {
      if (s_fired) {
        tTriggerUs = s_firedAtUs;
        return ((int32_t)(tTriggerUs - t0Us) < 0) ? TriggerResult::Early
                                                  : TriggerResult::Triggered;
      }
      if ((uint32_t)(micros() - t0Us) >= timeoutUs) return TriggerResult::Timeout;
    }
  }

  // Analog: tight polling loop. Trigger on the onset of the change, timestamped
  // at the first sample of the confirming run.
  uint8_t run = 0;
  uint32_t firstUs = 0;
  for (;;) {
    const int v = analogRead(CFG_PIN_LDR_AO);
    const uint32_t now = micros();
    if (beyond((float)v)) {
      if (run == 0) firstUs = now;
      if (++run >= CFG_ANALOG_CONFIRM_SAMPLES) {
        tTriggerUs = firstUs;
        return TriggerResult::Triggered;
      }
    } else {
      run = 0;
    }
    if ((uint32_t)(now - t0Us) >= timeoutUs) return TriggerResult::Timeout;
  }
}

bool LdrSensor::seesLight() { return doActive(); }

void LdrSensor::readRaw(int &analog, int &digital) {
  // Always read the pin, even if AO is configured absent, so raw mode can be
  // used to find out whether it is really there.
  analog = analogRead(CFG_PIN_LDR_AO);
  digital = digitalRead(CFG_PIN_LDR_DO);
}
