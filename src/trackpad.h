// Right trackpad "As Mouse" (Steam absolute_mouse, default settings), written from docs/04-trackpad-absolute-mouse-spec.md.
// Independent implementation; numbers come from the spec. Feed one call per HID report; it returns whole mouse counts.
#pragma once
#include <cmath>
#include <cstdint>

namespace pad {

struct Counts { int dx = 0, dy = 0; bool tick = false; };  // tick: Steam would send a haptic tick (docs/11)

// Per-axis position/velocity Kalman filter applied to the pad position before the mouse mode (spec, "Step 0").
class PositionFilter {
  bool on_ = false; double x_[4]{}, P_[2][2][2]{}; double px_ = 0, py_ = 0, w_ = 0; double s_;
  static double cl(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
  void R(double x, double y, double r[4]) const {
    static const double RS[4] = {24773.267578125, 27026.0859375, 49546.53515625, 54052.171875};  // float bits 0x46c18a89 0x46d3242c 0x47418a89 0x4753242c
    static const double RF[4] = {38403.52734375, 60866.87109375, 76807.0546875, 121733.7421875};
    double t = cl(std::hypot(x, y) / 32768.0);
    for (int i = 0; i < 4; i++) r[i] = RS[i] + (RF[i] - RS[i]) * t;
  }
 public:
  explicit PositionFilter(double strength = 0.5) : s_(strength) {}
  void reset() { on_ = false; }
  void update(double x, double y, double& ox, double& oy) {
    double r[4];
    if (!on_) {
      R(x, y, r); x_[0] = x; x_[1] = y; x_[2] = x_[3] = 0;
      for (int i = 0; i < 2; i++) { P_[i][0][0] = r[i]; P_[i][0][1] = P_[i][1][0] = 0; P_[i][1][1] = r[i + 2]; }
      px_ = x; py_ = y; w_ = 0; on_ = true; ox = x; oy = y; return;
    }
    const double z[4] = {x, y, x - px_, y - py_}; px_ = x; py_ = y;
    const double dt = 0.005;
    for (int i = 0; i < 2; i++) x_[i] += dt * x_[i + 2];
    const double lo = s_ * 200 + 50, hi = s_ * 1750 + 250, v = std::hypot(x_[2], x_[3]);
    w_ = 0.2 * cl((v - lo) / (hi - lo)) + 0.8 * w_;
    const double q = 50 + (10000 - 50) * cl(w_), qd[4] = {q, q, 2 * q, 2 * q};
    R(x, y, r);
    for (int i = 0; i < 2; i++) {
      double (&P)[2][2] = P_[i];
      double a = P[0][0] + dt * (P[1][0] + P[0][1]) + dt * dt * P[1][1] + qd[i], b = P[0][1] + dt * P[1][1], c = P[1][0] + dt * P[1][1], d = P[1][1] + qd[i + 2];
      double s00 = a + r[i], s11 = d + r[i + 2], det = s00 * s11 - b * c;
      double i00 = s11 / det, i01 = -b / det, i10 = -c / det, i11 = s00 / det;
      double k00 = a * i00 + b * i10, k01 = a * i01 + b * i11, k10 = c * i00 + d * i10, k11 = c * i01 + d * i11;
      double y0 = z[i] - x_[i], y1 = z[i + 2] - x_[i + 2];
      x_[i] += k00 * y0 + k01 * y1; x_[i + 2] += k10 * y0 + k11 * y1;
      double n00 = (1 - k00) * a - k01 * c, n01 = (1 - k00) * b - k01 * d, n10 = -k10 * a + (1 - k11) * c, n11 = -k10 * b + (1 - k11) * d;
      P[0][0] = n00; P[0][1] = n01; P[1][0] = n10; P[1][1] = n11;
    }
    ox = x_[0]; oy = x_[1];
  }
};

class AbsoluteMouse {
  static constexpr double kScale = 32767.0 / (3.0 * 1.053 * 100.0);  // pad units per count at sensitivity 100
  static constexpr int kEdge = -32500;                                 // touch ignored left of this raw x (ibex_mouse_leftside_filter)
  PositionFilter filt_;
  bool on_ = false; int px_ = 0, py_ = 0, ramp_ = 0;
  // Release-velocity window: 7 samples, newest 2 excluded. Fitted to the captures (docs/07); the binary defaults read are 5 and 1.
  static constexpr int kWin = 7, kExcl = 2;
  double hist_[kWin][2]{}; int histN_ = 0;
  double rx_ = 0, ry_ = 0;
  bool lastTouch_ = false; int lastX_ = 0, lastY_ = 0;
  bool mom_ = false; double vx_ = 0, vy_ = 0; double lastTickUs_ = 0;
  double g_;  // 9000 / interval_us
  // Haptic ticks: Steam adds each emitted movement above 100 pad units to a distance and ticks every 3000 (fitted to a
  // capture of Steam's 82 01 01 F7 writes; the convar default read is 9000, so one more factor of 3 sits on the path, docs/11).
  double hapAcc_ = 0; static constexpr double kTickDist = 3000, kTickMin = 100;
  Counts emit(double dx, double dy) {
    double d = std::hypot(dx, dy); bool tick = false; if (d > kTickMin) hapAcc_ += d; if (hapAcc_ > kTickDist) { hapAcc_ = std::fmod(hapAcc_, kTickDist); tick = true; }
    rx_ += dx / kScale; ry_ += -dy / kScale;
    Counts c; c.dx = (int)std::trunc(rx_); c.dy = (int)std::trunc(ry_); rx_ -= c.dx; ry_ -= c.dy; c.tick = tick; return c;
  }
 public:
  explicit AbsoluteMouse(double intervalUs = 4000) : g_(9000.0 / intervalUs) {}
  // touching: right-pad touch bit; rawX, rawY: raw pad position; tUs: report time in microseconds.
  Counts step(bool touching, int rawX, int rawY, double tUs) {
    // About 7 % of touching reports repeat the previous pad position (the pad scans slower than the 4 ms report rate).
    // Treating them as "no new pad sample" matches Steam's output much better (docs/07); Steam keeps per-pad new-data flags.
    bool repeat = touching && lastTouch_ && rawX == lastX_ && rawY == lastY_;
    lastTouch_ = touching; lastX_ = rawX; lastY_ = rawY;
    if (repeat) return {};
    bool t = touching; int x = rawX, y = rawY;
    if (t) {
      double fx, fy; filt_.update(rawX, rawY, fx, fy);
      if (std::fabs(fx) > 32767 || std::fabs(fy) > 32767) t = false; else { x = (int)fx; y = (int)fy; }
    } else filt_.reset();
    if (t && rawX < kEdge) t = false;
    if (t) return onTouch(x, y);
    if (on_) return onRelease(tUs);
    return onIdle(tUs);
  }
 private:
  Counts onTouch(int x, int y) {
    if (!on_) { on_ = true; px_ = x; py_ = y; ramp_ = 0; histN_ = 0; mom_ = false; return {}; }
    double w = ramp_ < 5 ? ramp_ / 5.0 : 1.0; if (ramp_ < 5) ramp_++;
    double dx = (x - px_) * w, dy = (y - py_) * w; px_ = x; py_ = y;
    if (histN_ == kWin) { for (int i = 1; i < kWin; i++) { hist_[i - 1][0] = hist_[i][0]; hist_[i - 1][1] = hist_[i][1]; } histN_ = kWin - 1; }
    hist_[histN_][0] = dx * g_; hist_[histN_][1] = dy * g_; histN_++;
    return emit(dx, dy);
  }
  Counts onRelease(double tUs) {
    on_ = false;
    int use = histN_ - kExcl; if (use <= 0) return {};
    double vx = 0, vy = 0; for (int i = 0; i < use; i++) { vx += hist_[i][0] / use; vy += hist_[i][1] / use; }
    if (std::hypot(vx, vy) <= 1000) return {};
    mom_ = true; vx_ = vx; vy_ = vy; lastTickUs_ = tUs;
    return emit(vx, vy);
  }
  Counts onIdle(double tUs) {
    Counts sum;
    while (mom_ && tUs - lastTickUs_ >= 5000) {
      lastTickUs_ += 5000;
      double k = std::fmin(1.0, std::hypot(vx_, vy_) / 200.0), f = 0.9 + (0.96 - 0.9) * k;
      vx_ *= f; vy_ *= f;
      if (std::fabs(vx_) < 0.01 && std::fabs(vy_) < 0.01) { mom_ = false; break; }
      Counts c = emit(vx_, vy_); sum.dx += c.dx; sum.dy += c.dy; sum.tick |= c.tick;
    }
    return sum;
  }
};

}  // namespace pad
