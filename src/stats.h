// Summary statistics and text histogram for a set of latency samples.
#pragma once
#include <Arduino.h>

struct Summary {
  size_t n = 0;
  float min = 0, p05 = 0, median = 0, mean = 0, p95 = 0, max = 0, sd = 0;
};

// Sorts `values` in place (ascending) and returns its statistics.
Summary summarize(float *values, size_t n);

// `sorted` must be ascending. One line per bucket of `bucketWidth`.
void printHistogram(Print &out, const float *sorted, size_t n, float bucketWidth,
                    uint8_t maxBuckets, uint8_t barWidth, const char *unit);
