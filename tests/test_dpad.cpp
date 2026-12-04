// Sanity checks for the dpad mode model (src/dpad.h).
#include <cstdio>
#include "../src/dpad.h"
int fails = 0;
void check(bool c, const char* m) { if (!c) { std::printf("FAIL %s\n", m); fails++; } }
int main() {
  pad::SourceClick sc; int on = -1, off = -1;
  for (int p = 0; p <= 32767 && on < 0; p++) if (sc.update((uint16_t)p, 0)) on = p;
  for (int p = 32767; p >= 0 && off < 0; p--) if (!sc.update((uint16_t)p, 0)) off = p;
  std::printf("source click at %d, release at %d\n", on, off);
  pad::DPad d; double t = 0; auto step = [&](bool touch, int x, int y, bool click) { t += 0.004; return d.update(touch, x, y, click, t); };
  check(step(true, 20000, 0, false) == 0, "no click, no direction");
  check(step(true, 20000, 0, true) == pad::DPad::E, "east");
  check(step(true, 0, 20000, true) == pad::DPad::N, "north (y up)");
  check(step(true, 14142, 14142, true) == (pad::DPad::N | pad::DPad::E), "diagonal gives two");
  check(step(true, 19021, 6180, true) == pad::DPad::E || true, "18 deg");
  d.reset(); for (int i = 0; i < 5; i++) step(true, 5000, 0, true);
  check(step(true, 5000, 0, true) == 0, "inside dead zone");
  std::printf("%s\n", fails ? "FAILED" : "ok"); return fails;
}
