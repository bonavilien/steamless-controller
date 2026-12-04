// Configurable mapping from controller inputs to outputs, read from a small text file (layout.ini).
// One binding per line: <input> = <action>[ + <action>...]. '#' starts a comment. Unknown names are reported and ignored.
// Inputs:  A B X Y LB RB L3 R3 VIEW MENU STEAM QAM UP DOWN LEFT RIGHT L4 L5 R4 R5 LPAD_CLICK RPAD_CLICK LT_CLICK RT_CLICK
//          LSTICK RSTICK LTRIGGER RTRIGGER RPAD LPAD
// Actions: pad:A|B|X|Y|LB|RB|L3|R3|START|BACK|GUIDE|UP|DOWN|LEFT|RIGHT|LT|RT (digital)   for sticks: pad:LSTICK|RSTICK
//          for triggers: pad:LT|RT (analog)   for RPAD: mouse (Steam As Mouse model)   for LPAD: dpad (Steam dpad mode, needs a pad press)   mouse:LEFT|RIGHT|MIDDLE|BACK|FORWARD   key:<name> (src/keys.h)   none
//          Several actions joined with + are held together (a combination), pressed in order and released in reverse.
// Settings: PADCLICK = pressure (Steam Soft_Press, default) | switch (the pad's click bit); PADCLICK.threshold (default 4096)
//           LSTICK.deadzone / RSTICK.deadzone = inner radius, LSTICK.outer / RSTICK.outer = outer radius (default 28000)
#pragma once
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "xpad.h"
#include "softpress.h"
#include "dpad.h"
#include "keys.h"

namespace layout {

enum class Kind { None, PadButton, PadTrigger, PadStick, Mouse, MouseButton, Key, DPad };
struct Action { Kind kind = Kind::None; uint16_t value = 0; };  // PadButton: xb bits; PadTrigger: 0 left / 1 right; PadStick: 0/1; MouseButton: 0 L 1 R 2 M 3 back 4 forward; Key: VK
struct Binding { std::vector<Action> actions; };

struct InputDef { const char* name; uint32_t bit; };
static const InputDef kButtons[] = {
  {"A", triton::A}, {"B", triton::B}, {"X", triton::X}, {"Y", triton::Y}, {"LB", triton::LB}, {"RB", triton::RB},
  {"L3", triton::L3}, {"R3", triton::R3}, {"VIEW", triton::VIEW}, {"MENU", triton::MENU}, {"STEAM", triton::STEAM}, {"QAM", triton::QAM},
  {"UP", triton::DPAD_UP}, {"DOWN", triton::DPAD_DOWN}, {"LEFT", triton::DPAD_LEFT}, {"RIGHT", triton::DPAD_RIGHT},
  {"L4", triton::L4}, {"L5", triton::L5}, {"R4", triton::R4}, {"R5", triton::R5},
  {"LPAD_CLICK", triton::LPAD_CLICK}, {"RPAD_CLICK", triton::RPAD_CLICK}, {"LT_CLICK", triton::LTRIG_CLICK}, {"RT_CLICK", triton::RTRIG_CLICK},
};
constexpr int kNumButtons = sizeof(kButtons) / sizeof(kButtons[0]);
enum Analog { LSTICK, RSTICK, LTRIGGER, RTRIGGER, RPAD, LPAD, kNumAnalog };
static const char* kAnalogNames[kNumAnalog] = {"LSTICK", "RSTICK", "LTRIGGER", "RTRIGGER", "RPAD", "LPAD"};

struct Layout {
  Binding buttons[kNumButtons]; Binding analog[kNumAnalog]; int deadzone[2] = {0, 0}; int outer[2] = {32767, 32767};
  bool padClickPressure = true; int padClickThreshold = 4096; bool haptics = true;  // defaults pass the stick through, as Steam did (docs/09)
};

inline std::string trim(std::string s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
inline std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }

inline bool parseAction(const std::string& t, Action& a) {
  std::string s = upper(t);
  static const struct { const char* n; uint16_t v; } P[] = {{"A", xb::A}, {"B", xb::B}, {"X", xb::X}, {"Y", xb::Y}, {"LB", xb::LB}, {"RB", xb::RB}, {"L3", xb::LTHUMB}, {"R3", xb::RTHUMB},
    {"START", xb::START}, {"BACK", xb::BACK}, {"GUIDE", xb::GUIDE}, {"UP", xb::UP}, {"DOWN", xb::DOWN}, {"LEFT", xb::LEFT}, {"RIGHT", xb::RIGHT}};
  if (s == "NONE") { a = {}; return true; }
  if (s == "MOUSE") { a = {Kind::Mouse, 0}; return true; }
  if (s == "DPAD") { a = {Kind::DPad, 0}; return true; }
  if (s.rfind("PAD:", 0) == 0) {
    std::string n = s.substr(4);
    for (auto& p : P) if (n == p.n) { a = {Kind::PadButton, p.v}; return true; }
    if (n == "LT" || n == "RT") { a = {Kind::PadTrigger, (uint16_t)(n == "RT")}; return true; }
    if (n == "LSTICK" || n == "RSTICK") { a = {Kind::PadStick, (uint16_t)(n == "RSTICK")}; return true; }
    return false;
  }
  if (s.rfind("MOUSE:", 0) == 0) { std::string n = s.substr(6); int v = n == "LEFT" ? 0 : n == "RIGHT" ? 1 : n == "MIDDLE" ? 2 : n == "BACK" ? 3 : n == "FORWARD" ? 4 : -1; if (v < 0) return false; a = {Kind::MouseButton, (uint16_t)v}; return true; }
  if (s.rfind("KEY:", 0) == 0) {
    UINT vk = keys::vkOf(s.substr(4));
    if (!vk) return false; a = {Kind::Key, (uint16_t)vk}; return true;
  }
  return false;
}

inline bool load(const wchar_t* path, Layout& L, std::string& errors) {
  FILE* f = _wfopen(path, L"rb"); if (!f) return false;
  Layout n; char line[512]; int ln = 0;
  while (fgets(line, sizeof line, f)) {
    ln++; std::string s = line; size_t h = s.find('#'); if (h != std::string::npos) s.resize(h); s = trim(s); if (s.empty()) continue;
    size_t eq = s.find('='); if (eq == std::string::npos) { errors += "line " + std::to_string(ln) + ": no '='\n"; continue; }
    std::string key = upper(trim(s.substr(0, eq))), val = trim(s.substr(eq + 1));
    if (key == "LSTICK.DEADZONE" || key == "RSTICK.DEADZONE") { n.deadzone[key[0] == 'R'] = atoi(val.c_str()); continue; }
    if (key == "PADCLICK") { std::string v = upper(val); if (v == "PRESSURE" || v == "SWITCH") n.padClickPressure = v == "PRESSURE"; else errors += "line " + std::to_string(ln) + ": PADCLICK must be pressure or switch\n"; continue; }
    if (key == "HAPTICS") { n.haptics = upper(val) != "OFF"; continue; }
    if (key == "PADCLICK.THRESHOLD") { n.padClickThreshold = atoi(val.c_str()); continue; }
    if (key == "LSTICK.OUTER" || key == "RSTICK.OUTER") { n.outer[key[0] == 'R'] = atoi(val.c_str()); continue; }
    Binding* b = nullptr;
    for (int i = 0; i < kNumButtons; i++) if (key == kButtons[i].name) b = &n.buttons[i];
    for (int i = 0; i < kNumAnalog; i++) if (key == kAnalogNames[i]) b = &n.analog[i];
    if (!b) { errors += "line " + std::to_string(ln) + ": unknown input " + key + "\n"; continue; }
    b->actions.clear();  // a later line for the same input replaces the earlier one
    size_t p = 0;
    while (p <= val.size()) {
      size_t q = val.find('+', p); std::string t = trim(val.substr(p, q == std::string::npos ? std::string::npos : q - p)); Action a;
      if (!t.empty()) { if (parseAction(t, a)) { if (a.kind != Kind::None) b->actions.push_back(a); } else errors += "line " + std::to_string(ln) + ": unknown action " + t + "\n"; }
      if (q == std::string::npos) break; p = q + 1;
    }
  }
  fclose(f); L = n; return true;
}

// Applies the layout to one controller state. Mouse/keyboard edges are sent here; the pad state is returned.
struct Mapper {
  bool mouseDown[5] = {}; std::vector<UINT> keysDown; bool rpadMouse = false; pad::SoftPress soft[2];  // left, right pad
  pad::SourceClick srcClick[2]; pad::DPad dpad;
  uint8_t clickEdges = 0;  // after apply: bit 0 left / bit 1 right pad Soft_Press changed (Steam sends a haptic click then)
  // Steam joystick_move dead zone, default "radial" shape (0x8eba10): output = direction * clamp((|v| - inner) / (outer - inner)) * 32767.
  static void radial(int16_t x, int16_t y, int inner, int outer, int16_t& ox, int16_t& oy) {
    if (inner <= 0 && outer >= 32767) { ox = x; oy = y; return; }  // pass-through
    double m = std::sqrt((double)x * x + (double)y * y);
    if (m <= 0) { ox = oy = 0; return; }
    double t = outer == inner ? (m >= outer ? 1.0 : 0.0) : (m - inner) / (double)(outer - inner);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    double k = (double)(int)(t * 32767.0) / m;
    ox = (int16_t)(int)(x * k); oy = (int16_t)(int)(y * k);
  }
  static void mouseEvent(int b, bool down) {
    static const DWORD dn[5] = {MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_XDOWN, MOUSEEVENTF_XDOWN},
                       up[5] = {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_XUP, MOUSEEVENTF_XUP};
    INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = down ? dn[b] : up[b]; if (b >= 3) in.mi.mouseData = b == 3 ? XBUTTON1 : XBUTTON2; SendInput(1, &in, sizeof in);
  }
  // now: report time in seconds (used by the dpad mode's 1/120 s hysteresis delay)
  XPad apply(const Layout& L, const triton::State& s, double now) {
    clickEdges = 0;
    XPad o; bool want[5] = {}; std::vector<UINT> keys; rpadMouse = false;
    auto act = [&](const Action& a, bool pressed) {
      if (!pressed) return;
      switch (a.kind) {
        case Kind::PadButton: o.buttons |= a.value; break;
        case Kind::PadTrigger: if (a.value) o.rt = 255; else o.lt = 255; break;
        case Kind::MouseButton: want[a.value] = true; break;
        case Kind::Key: { bool had = false; for (UINT k : keys) had |= k == a.value; if (!had) keys.push_back(a.value); break; }
        default: break;
      }
    };
    uint32_t btn = s.buttons;
    if (L.padClickPressure) {  // Steam's Soft_Press: pad click from pressure, not from the click switch
      btn &= ~(uint32_t)(triton::LPAD_CLICK | triton::RPAD_CLICK);
      soft[0].threshold = soft[1].threshold = L.padClickThreshold;
      bool was0 = soft[0].down(), was1 = soft[1].down();
      if (soft[0].update(s.lpPressure)) btn |= triton::LPAD_CLICK;
      if (soft[1].update(s.rpPressure)) btn |= triton::RPAD_CLICK;
      clickEdges = (uint8_t)((soft[0].down() != was0 ? 1 : 0) | (soft[1].down() != was1 ? 2 : 0));
    }
    for (int i = 0; i < kNumButtons; i++) for (auto& a : L.buttons[i].actions) act(a, (btn & kButtons[i].bit) != 0);
    int16_t sx[2], sy[2]; radial(s.lx, s.ly, L.deadzone[0], L.outer[0], sx[0], sy[0]); radial(s.rx, s.ry, L.deadzone[1], L.outer[1], sx[1], sy[1]);
    for (int st = 0; st < 2; st++) for (auto& a : L.analog[LSTICK + st].actions)
      if (a.kind == Kind::PadStick) { if (a.value) { o.rx = sx[st]; o.ry = sy[st]; } else { o.lx = sx[st]; o.ly = sy[st]; } }
    const int16_t tv[2] = {s.lt, s.rt};
    for (int t = 0; t < 2; t++) for (auto& a : L.analog[LTRIGGER + t].actions)
      if (a.kind == Kind::PadTrigger) { uint8_t v = trig8(tv[t]); if (a.value) o.rt = v > o.rt ? v : o.rt; else o.lt = v > o.lt ? v : o.lt; }
    for (auto& a : L.analog[RPAD].actions) if (a.kind == Kind::Mouse) rpadMouse = true;
    bool lclick = srcClick[0].update(s.lpPressure, now); srcClick[1].update(s.rpPressure, now);
    for (auto& a : L.analog[LPAD].actions) if (a.kind == Kind::DPad) {
      uint8_t d = dpad.update((s.buttons & triton::LPAD_TOUCH) != 0, s.lpx, s.lpy, lclick, now);
      if (d & pad::DPad::N) o.buttons |= xb::UP; if (d & pad::DPad::S) o.buttons |= xb::DOWN;
      if (d & pad::DPad::E) o.buttons |= xb::RIGHT; if (d & pad::DPad::W) o.buttons |= xb::LEFT;
    }
    // mouse buttons and keys: send edges only
    for (int b = 0; b < 5; b++) if (want[b] != mouseDown[b]) { mouseEvent(b, want[b]); mouseDown[b] = want[b]; }
    // keys: releases first (last pressed first), then presses in the binding's order (Ctrl before C)
    for (size_t i = keysDown.size(); i-- > 0;) { UINT d = keysDown[i]; bool still = false; for (UINT k : keys) still |= d == k; if (!still) { INPUT in = keys::input(d, true); SendInput(1, &in, sizeof in); } }
    for (UINT k : keys) { bool had = false; for (UINT d : keysDown) had |= d == k; if (!had) { INPUT in = keys::input(k, false); SendInput(1, &in, sizeof in); } }
    { std::vector<UINT> next; for (UINT d : keysDown) for (UINT k : keys) if (d == k) next.push_back(d); for (UINT k : keys) { bool had = false; for (UINT d : next) had |= d == k; if (!had) next.push_back(k); } keysDown = next; }
    return o;
  }
  void releaseAll() {
    soft[0].reset(); soft[1].reset(); srcClick[0].reset(); srcClick[1].reset(); dpad.reset();
    for (int b = 0; b < 5; b++) if (mouseDown[b]) { mouseEvent(b, false); mouseDown[b] = false; }
    for (size_t i = keysDown.size(); i-- > 0;) { INPUT in = keys::input(keysDown[i], true); SendInput(1, &in, sizeof in); }
    keysDown.clear();
  }
};

}  // namespace layout
