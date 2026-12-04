// Checks the Soft_Press thresholds derived in docs/10: press at raw pressure >= 2741, release at <= 1410 (no curve, matches Steam).
#include <cstdio>
#include "../src/softpress.h"
int main() {
  pad::SoftPress s; int on = -1, off = -1;
  for (int p = 0; p <= 32767 && on < 0; p++) if (s.update((uint16_t)p)) on = p;
  for (int p = 32767; p >= 0 && off < 0; p--) if (!s.update((uint16_t)p)) off = p;
  std::printf("press at %d, release at %d\n", on, off);
  return on == 2741 && off == 1410 ? 0 : 1;
}
