// Replays a capture CSV through pad::AbsoluteMouse and prints one line per emitted move: t_us,dx,dy.
// Usage: replay_trackpad <capture.csv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/trackpad.h"

static int hexv(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
int main(int argc, char** argv) {
  if (argc < 2) return 2;
  FILE* f = std::fopen(argv[1], "rb"); if (!f) return 1;
  pad::AbsoluteMouse m; static char line[4096];
  while (std::fgets(line, sizeof line, f)) {
    char* c1 = std::strchr(line, ','); if (!c1 || c1[1] != 'R') continue;
    double t = std::atof(line);
    char* hx = std::strchr(c1 + 3, ','); if (!hx) continue; hx++;
    unsigned char b[64]; int n = 0;
    while (n < 64 && hx[0] && hx[1] && hx[0] != '\r' && hx[0] != '\n') { b[n++] = (unsigned char)(hexv(hx[0]) * 16 + hexv(hx[1])); hx += 2; }
    if (n < 30 || b[0] != 0x42) continue;
    unsigned btn = b[2] | b[3] << 8 | b[4] << 16 | (unsigned)b[5] << 24;
    short x = (short)(b[24] | b[25] << 8), y = (short)(b[26] | b[27] << 8);
    pad::Counts k = m.step(btn & 0x200000, x, y, t);
    if (k.dx || k.dy) std::printf("%.1f,%d,%d\n", t, k.dx, k.dy);
  }
  return 0;
}
