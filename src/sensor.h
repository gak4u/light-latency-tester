// Light sensor interface. The trial logic in main.cpp only talks to this, so a
// photodiode (or anything else) can replace the LDR by adding one new class.
#pragma once
#include <Arduino.h>

enum class TriggerSource : uint8_t { Analog = 0, Digital = 1 };

struct Baseline {
  float mean = 0;    // dark level, sensor units (ADC counts for the LDR)
  float noise = 0;   // standard deviation over the baseline window
  bool valid = false;
};

enum class TriggerResult : uint8_t {
  Triggered,
  Timeout,
  Early,  // fired before the light was switched on
};

class LightSensor {
 public:
  virtual ~LightSensor() {}

  virtual const char *name() const = 0;
  // One-line accuracy warning shown in the summary, or nullptr if none applies.
  virtual const char *limitationWarning() const { return nullptr; }

  virtual void begin() = 0;

  virtual bool supports(TriggerSource src) const = 0;
  virtual void setTriggerSource(TriggerSource src) = 0;
  virtual TriggerSource triggerSource() const = 0;

  // Block until the sensor has settled at its dark level. false on timeout.
  virtual bool waitForDark(uint32_t timeoutMs) = 0;
  // Sample the dark level for durationMs.
  virtual Baseline readBaseline(uint32_t durationMs) = 0;
  // Quick check that the sensor still sits at the given baseline.
  virtual bool atBaseline(const Baseline &base) = 0;

  // arm() is called just before the light goes on, waitForTrigger() just after.
  // t0Us is the micros() timestamp of light-on; tTriggerUs receives the
  // timestamp of the detection.
  virtual void arm(const Baseline &base) = 0;
  virtual TriggerResult waitForTrigger(uint32_t t0Us, uint32_t timeoutUs,
                                       uint32_t &tTriggerUs) = 0;
  virtual void disarm() = 0;

  // True while the sensor currently reports light (instantaneous, unfiltered).
  virtual bool seesLight() = 0;

  // Unprocessed readings for raw mode. -1 where a channel does not exist.
  virtual void readRaw(int &analog, int &digital) = 0;
};
