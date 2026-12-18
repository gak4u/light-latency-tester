// LDR module with LM393 comparator: AO (analog) and DO (digital) outputs.
#pragma once
#include "sensor.h"

class LdrSensor : public LightSensor {
 public:
  const char *name() const override { return "LDR+LM393"; }
  const char *limitationWarning() const override;

  void begin() override;

  bool supports(TriggerSource src) const override;
  void setTriggerSource(TriggerSource src) override { src_ = src; }
  TriggerSource triggerSource() const override { return src_; }

  bool waitForDark(uint32_t timeoutMs) override;
  Baseline readBaseline(uint32_t durationMs) override;
  bool atBaseline(const Baseline &base) override;

  void arm(const Baseline &base) override;
  TriggerResult waitForTrigger(uint32_t t0Us, uint32_t timeoutUs,
                               uint32_t &tTriggerUs) override;
  void disarm() override;

  bool seesLight() override;
  void readRaw(int &analog, int &digital) override;

 private:
  struct Window {
    float mean = 0;
    float sd = 0;
    bool doSeenActive = false;
  };
  Window sampleWindow(uint32_t durationMs);
  float thresholdFor(const Baseline &base) const;
  bool beyond(float value) const;

  TriggerSource src_ = TriggerSource::Analog;
  float armedMean_ = 0;
  float armedThreshold_ = 0;
};
