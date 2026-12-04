// Steam trackpad "click" and "dpad" mode for this controller, default settings (docs/10-soft-press.md).
#pragma once
#include <cmath>
#include <cstdint>

namespace pad {

// Steam's generic hysteresis (0x681fa0): threshold t, band = |range * pct| / 100, optional minimum time between changes.
struct Hysteresis {
  float t = 0, pct = 10, range = 32767; double debounce = 0;
  bool down = false; double next = 0;
  bool update(float v, double now) {
    if (now < next) return down;
    float band = std::fabs(range * pct) / 100.0f, th = t;
    if (th - band < 0) th = band + 1.1920929e-7f;
    if (band + th > range) th = (range - band) - 1.1920929e-7f;
    bool cond = down ? (th - band < v) : (th + band < v);
    if (cond != down) { down = cond; next = now + debounce; }
    return down;
  }
  void reset() { down = false; next = 0; }
};

// Pad pressure curve (0x6875a0); curve 2.0 is linear. 1.0 on the author's controller (pad_*_pressure_curve).
inline int curvedPressure(uint16_t raw, float c) {
  if (c == 2.0f) return raw;
  float f = (float)(int)raw / 20000.0f; if (f > 1.0f) f = 1.0f;
  int q = (int)(((f * c) / ((c - f) + 1.0f)) * 20000.0f);
  return q < 0 ? 0 : q > 20000 ? 20000 : q;
}

// The pad "click" Steam builds from pressure for this controller type (trackpad source, 0x68b090 / 0x68ab60):
// threshold 1720 on the curved pressure, band 1 % of 32767. Raw pressure: click at >= 3716, release at <= 2603 (curve 1.0).
struct SourceClick {
  Hysteresis h{1720.0f, 1.0f, 32767.0f, 0.0};
  float curve = 2.0f;  // none: Steam applied no curve in the press recording (docs/10)
  bool update(uint16_t raw, double now) { return h.update((float)curvedPressure(raw, curve), now); }
  void reset() { h.reset(); }
};

// Steam "dpad" mode on a trackpad (CDPadMode, update 0x8d70f0, directions 0x8d7750), defaults: requires_click 1,
// deadzone 10000, layout 1, overlap_region 4000.
//  - directions only while the pad's pressure click (SourceClick) is down (requires_click)
//  - pad position magnitude through a hysteresis: threshold = deadzone, band 1.25 %, 1/120 s between changes
//  - each direction covers +-(pi/(overlap/1000) + pi/2)/2 around its axis (67.5 deg by default, so diagonals give two),
//    widened by w/50 while held and narrowed by w/50 while not held
class DPad {
  Hysteresis mag_{10000.0f, 1.25f, 32767.0f, 1.0 / 120.0};
  uint8_t held_ = 0;  // bit 0 north, 1 south, 2 east, 3 west
 public:
  int deadzone = 10000, overlap = 4000, layout = 1; bool requiresClick = true;
  enum : uint8_t { N = 1, S = 2, E = 4, W = 8 };
  uint8_t update(bool touching, int x, int y, bool click, double now) {
    if (!touching) { x = 0; y = 0; }  // the source zeroes the position without touch
    mag_.t = (float)deadzone;
    float m = std::sqrt((float)x * (float)x + (float)y * (float)y);
    bool out = mag_.update(m, now);
    bool active = out && (float)deadzone * 0.25f < m;
    uint8_t dirs = 0;
    if (active && (!requiresClick || click)) {
      const float pi = 3.1415927f, w = layout == 0 ? pi / 2 : pi / ((float)overlap / 1000.0f) + pi / 2;
      const float half = w * 0.5f, hyst = w / 50.0f;
      float a = std::atan2((float)y, (float)x); if (a < 0) a += 2 * pi;
      static const struct { uint8_t bit; float centre; } D[4] = {{E, 0.0f}, {N, 1.5707964f}, {W, 3.1415927f}, {S, 4.712389f}};
      for (auto& d : D) {
        float lo, hi; if (held_ & d.bit) { lo = -half - hyst; hi = half + hyst; } else { lo = -half + hyst; hi = half - hyst; }
        float diff = a - d.centre; if (diff > pi / 2) diff -= 2 * pi;
        if (lo < diff && diff < hi) dirs |= d.bit;
      }
    }
    held_ = dirs;
    return dirs;
  }
  void reset() { mag_.reset(); held_ = 0; }
};

}  // namespace pad
