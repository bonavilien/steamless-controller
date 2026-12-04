// Triton (2026 Steam Controller) input report decoding. Layout from public SDL headers; see docs/03-triton-protocol.md.
#pragma once
#include <cstdint>
#include <cstring>

namespace triton {
enum Button : uint32_t {
  A = 1u << 0, B = 1u << 1, X = 1u << 2, Y = 1u << 3, QAM = 1u << 4, R3 = 1u << 5, VIEW = 1u << 6, R4 = 1u << 7,
  R5 = 1u << 8, RB = 1u << 9, DPAD_DOWN = 1u << 10, DPAD_RIGHT = 1u << 11, DPAD_LEFT = 1u << 12, DPAD_UP = 1u << 13,
  MENU = 1u << 14, L3 = 1u << 15, STEAM = 1u << 16, L4 = 1u << 17, L5 = 1u << 18, LB = 1u << 19,
  RSTICK_TOUCH = 1u << 20, RPAD_TOUCH = 1u << 21, RPAD_CLICK = 1u << 22, RTRIG_CLICK = 1u << 23,
  LSTICK_TOUCH = 1u << 24, LPAD_TOUCH = 1u << 25, LPAD_CLICK = 1u << 26, LTRIG_CLICK = 1u << 27,
  RGRIP_TOUCH = 1u << 28, LGRIP_TOUCH = 1u << 29,
};
struct State {
  uint8_t seq = 0; uint32_t buttons = 0;
  int16_t lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
  int16_t lpx = 0, lpy = 0, rpx = 0, rpy = 0; uint16_t lpPressure = 0, rpPressure = 0;
  uint32_t imuTs = 0; int16_t accel[3] = {}, gyro[3] = {}; bool imuTs16 = false;
};
enum class Kind { None, State, Connect, Disconnect, Battery };

template <class T> inline T rd(const uint8_t* p) { T v; std::memcpy(&v, p, sizeof v); return v; }

// Parses one input report including its report id. Short or unknown reports return None.
inline Kind parse(const uint8_t* r, size_t n, State& s) {
  if (n < 2) return Kind::None;
  switch (r[0]) {
    case 0x42: case 0x45: case 0x47: {
      const bool ts16 = r[0] == 0x47;
      const size_t imu = 30, need = imu + (ts16 ? 2 : 4) + 12;
      if (n < need) return Kind::None;
      s.seq = r[1]; s.buttons = rd<uint32_t>(r + 2);
      s.lt = rd<int16_t>(r + 6); s.rt = rd<int16_t>(r + 8);
      s.lx = rd<int16_t>(r + 10); s.ly = rd<int16_t>(r + 12); s.rx = rd<int16_t>(r + 14); s.ry = rd<int16_t>(r + 16);
      s.lpx = rd<int16_t>(r + 18); s.lpy = rd<int16_t>(r + 20); s.lpPressure = rd<uint16_t>(r + 22);
      s.rpx = rd<int16_t>(r + 24); s.rpy = rd<int16_t>(r + 26); s.rpPressure = rd<uint16_t>(r + 28);
      s.imuTs16 = ts16; s.imuTs = ts16 ? rd<uint16_t>(r + imu) : rd<uint32_t>(r + imu);
      const uint8_t* q = r + imu + (ts16 ? 2 : 4);
      for (int i = 0; i < 3; i++) { s.accel[i] = rd<int16_t>(q + 2 * i); s.gyro[i] = rd<int16_t>(q + 6 + 2 * i); }
      return Kind::State;
    }
    case 0x43: return Kind::Battery;
    case 0x46: case 0x79: return r[1] == 2 ? Kind::Connect : r[1] == 1 ? Kind::Disconnect : Kind::None;
  }
  return Kind::None;
}
}  // namespace triton
