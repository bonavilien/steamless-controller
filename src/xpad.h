// XInput-shaped pad state and the plain button/stick/trigger mapping for the reference layout.
// Stick response curves, dead zones and trigger thresholds are intentionally identity here until step 5.
#pragma once
#include "triton.h"

struct XPad {
  uint16_t buttons = 0; uint8_t lt = 0, rt = 0; int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  bool operator==(const XPad& o) const { return buttons == o.buttons && lt == o.lt && rt == o.rt && lx == o.lx && ly == o.ly && rx == o.rx && ry == o.ry; }
};
namespace xb {
enum : uint16_t { UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, START = 0x10, BACK = 0x20, LTHUMB = 0x40, RTHUMB = 0x80, LB = 0x100, RB = 0x200, GUIDE = 0x400, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000 };
}
struct XSink { virtual ~XSink() {} virtual bool send(const XPad&) = 0; void neutral() { send(XPad{}); } };

// Steam trigger output, measured 2026-12-04 (docs/09): floor(clamp((v - 1000) / 31000) * 255); matched 100% of 81340 samples
// (99.88% against the newest report, the rest one report later).
inline uint8_t trig8(int16_t v) { double t = (v - 1000) / 31000.0; t = t < 0 ? 0 : t > 1 ? 1 : t; return (uint8_t)(int)(t * 255.0); }
inline XPad mapStandard(const triton::State& s) {
  using namespace triton; XPad o;
  static const struct { uint32_t in; uint16_t out; } M[] = {
    {A, xb::A}, {B, xb::B}, {X, xb::X}, {Y, xb::Y}, {LB, xb::LB}, {RB, xb::RB}, {L3, xb::LTHUMB}, {R3, xb::RTHUMB},
    {DPAD_UP, xb::UP}, {DPAD_DOWN, xb::DOWN}, {DPAD_LEFT, xb::LEFT}, {DPAD_RIGHT, xb::RIGHT},
    {VIEW, xb::START}, {MENU, xb::BACK}, {STEAM, xb::GUIDE},  // SDL maps the VIEW bit to START and MENU bit to BACK; verify on hardware
  };
  for (auto& m : M) if (s.buttons & m.in) o.buttons |= m.out;
  o.lt = trig8(s.lt); o.rt = trig8(s.rt); o.lx = s.lx; o.ly = s.ly; o.rx = s.rx; o.ry = s.ry;
  return o;
}
