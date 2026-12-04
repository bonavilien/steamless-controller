// Counts haptic ticks from src/trackpad.h over a capture's right-pad reports and writes their times (ms) to stdout.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/trackpad.h"
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); if (!f) return 1; char line[512]; pad::AbsoluteMouse m; int n = 0;
  while (fgets(line, sizeof line, f)) {
    char* p = strchr(line, ','); if (!p || strncmp(p, ",R,", 3)) continue; double t = atof(line);
    char* h = strchr(p + 3, ','); if (!h) continue; h++; unsigned char b[64]; int k = 0;
    while (k < 64 && h[0] && h[1] && h[0] != '\r' && h[0] != '\n') { unsigned v; sscanf(h, "%2x", &v); b[k++] = (unsigned char)v; h += 2; }
    if (k < 30 || b[0] != 0x42) continue;
    unsigned btn; memcpy(&btn, b + 2, 4); short x, y; memcpy(&x, b + 24, 2); memcpy(&y, b + 26, 2);
    pad::Counts c = m.step(btn & 0x200000, x, y, t);
    if (c.tick) { printf("%.1f\n", t / 1000.0); n++; }
  }
  fprintf(stderr, "ticks %d\n", n); return 0;
}
