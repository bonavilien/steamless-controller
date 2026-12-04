// Steam "Soft_Press" activator for a trackpad click, default settings (docs/10-soft-press.md).
// Steam ignores the pad's click switch here and thresholds the pad pressure:
//   1. pad pressure curve (controller setting pad_*_pressure_curve, 1.0 on the author's controller; 2.0 means linear), 0x6875a0:
//        f = min(p / 20000, 1);  q = trunc(f * c / (c - f + 1) * 20000), clamped to 0..20000
//   2. activator response, 0x643950: v = 32767 * clamp(q / 32767, 0, 1)^0.75
//   3. hysteresis, 0x681fa0: threshold t = activation_threshold (default 4096), band = range * 5 / 100 with range = 20000 for a
//      trackpad click (0x644420). Press when v > t + band, release when v <= t - band. No debounce time by default.
#pragma once
#include <cmath>
#include <cstdint>

namespace pad {

class SoftPress {
  bool down_ = false;
 public:
  int threshold = 4096;     // activation_threshold
  float curve = 2.0f;       // pressure curve; 2.0 = none. A press recording showed Steam applies none here (docs/10)
  static constexpr float kRange = 20000.0f, kBandPct = 5.0f;
  float value(uint16_t raw) const {
    int q = raw;
    if (curve != 2.0f) {
      float f = (float)(int)raw / 20000.0f; if (f > 1.0f) f = 1.0f;
      q = (int)(((f * curve) / ((curve - f) + 1.0f)) * 20000.0f);
      if (q < 0) q = 0; if (q > 20000) q = 20000;
    }
    float x = (float)q / 32767.0f; x = x < 0 ? 0 : x > 1 ? 1 : x;
    return std::pow(x, 0.75f) * 32767.0f;
  }
  bool update(uint16_t raw) {
    float band = std::fabs(kRange * kBandPct) / 100.0f, t = (float)threshold;
    if (t - band < 0) t = band + 1.1920929e-7f;
    if (band + t > kRange) t = (kRange - band) - 1.1920929e-7f;
    float v = value(raw);
    if (!down_) { if (t + band < v) down_ = true; }
    else if (!(t - band < v)) down_ = false;
    return down_;
  }
  void reset() { down_ = false; }
  bool down() const { return down_; }
};

}  // namespace pad
