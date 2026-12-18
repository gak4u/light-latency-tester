#include "stats.h"

#include <math.h>

#include <algorithm>

// Linear-interpolated percentile of an ascending array, p in 0..1.
static float percentile(const float *sorted, size_t n, float p) {
  if (n == 0) return 0;
  if (n == 1) return sorted[0];
  const float pos = p * (n - 1);
  const size_t i = (size_t)pos;
  if (i + 1 >= n) return sorted[n - 1];
  const float frac = pos - i;
  return sorted[i] + frac * (sorted[i + 1] - sorted[i]);
}

Summary summarize(float *values, size_t n) {
  Summary s;
  s.n = n;
  if (n == 0) return s;
  std::sort(values, values + n);

  double sum = 0;
  for (size_t i = 0; i < n; i++) sum += values[i];
  const double mean = sum / n;
  double sq = 0;
  for (size_t i = 0; i < n; i++) sq += (values[i] - mean) * (values[i] - mean);

  s.min = values[0];
  s.max = values[n - 1];
  s.mean = (float)mean;
  s.sd = n > 1 ? (float)sqrt(sq / (n - 1)) : 0;
  s.p05 = percentile(values, n, 0.05f);
  s.median = percentile(values, n, 0.50f);
  s.p95 = percentile(values, n, 0.95f);
  return s;
}

void printHistogram(Print &out, const float *sorted, size_t n, float bucketWidth,
                    uint8_t maxBuckets, uint8_t barWidth, const char *unit) {
  if (n == 0) {
    out.println("  (no samples)");
    return;
  }
  const float lo = floorf(sorted[0] / bucketWidth) * bucketWidth;
  size_t buckets = (size_t)floorf((sorted[n - 1] - lo) / bucketWidth) + 1;
  bool clipped = false;
  if (buckets > maxBuckets) {
    buckets = maxBuckets;  // the last bucket collects everything above
    clipped = true;
  }

  uint16_t counts[buckets];
  for (size_t b = 0; b < buckets; b++) counts[b] = 0;
  for (size_t i = 0; i < n; i++) {
    size_t b = (size_t)floorf((sorted[i] - lo) / bucketWidth);
    if (b >= buckets) b = buckets - 1;
    counts[b]++;
  }
  uint16_t peak = 1;
  for (size_t b = 0; b < buckets; b++) peak = std::max(peak, counts[b]);

  for (size_t b = 0; b < buckets; b++) {
    const float from = lo + b * bucketWidth;
    const bool last = clipped && b == buckets - 1;
    if (last) {
      out.printf("  %6.0f+      %s |", from, unit);
    } else {
      out.printf("  %6.0f-%-6.0f%s |", from, from + bucketWidth, unit);
    }
    uint16_t bar = (uint32_t)counts[b] * barWidth / peak;
    if (counts[b] > 0 && bar == 0) bar = 1;
    for (uint16_t i = 0; i < bar; i++) out.print('#');
    out.printf(" %u\n", counts[b]);
  }
}
