#include "../src/xpad.h"
#include <cstdio>
static int fails; 
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
  uint8_t r[54] = {0x42, 7}; triton::State s;
  auto put16 = [&](int o, int v) { r[o] = v & 255; r[o + 1] = (v >> 8) & 255; };
  uint32_t b = triton::A | triton::RPAD_TOUCH | triton::VIEW; std::memcpy(r + 2, &b, 4);
  put16(6, 0); put16(8, 32767); put16(10, -32768); put16(16, 123); put16(24, -5); put16(26, 6); put16(28, 900);
  CHECK(triton::parse(r, 54, s) == triton::Kind::State);
  CHECK(s.seq == 7 && s.rt == 32767 && s.lx == -32768 && s.ry == 123 && s.rpx == -5 && s.rpy == 6 && s.rpPressure == 900);
  XPad p = mapStandard(s);
  CHECK(p.buttons == (xb::A | xb::START)); CHECK(p.rt == 255 && p.lt == 0 && p.lx == -32768);
  CHECK(triton::parse(r, 20, s) == triton::Kind::None);               // short report rejected
  uint8_t c[2] = {0x46, 2}; CHECK(triton::parse(c, 2, s) == triton::Kind::Connect); c[1] = 1; CHECK(triton::parse(c, 2, s) == triton::Kind::Disconnect); c[0] = 0x79; CHECK(triton::parse(c, 2, s) == triton::Kind::Disconnect);
  std::printf(fails ? "%d failures\n" : "all passed\n", fails); return fails != 0;
}
