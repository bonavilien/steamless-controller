// Replays a capture's right-pad reports through src/trackpad.h and prints model counts per 2 s window next to the injected
// mouse counts recorded in the same capture (device id 1 = injected). Also reports sequence gaps in the HID reports.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include "../src/trackpad.h"
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); if (!f) return 1; char line[512]; pad::AbsoluteMouse m;
  std::map<int, double> mod, inj; int lastSeq = -1, gaps = 0, reports = 0; const char* injId = argc > 2 ? argv[2] : "1";
  while (fgets(line, sizeof line, f)) {
    double t = atof(line); char* p = strchr(line, ','); if (!p) continue; int w = (int)(t / 2e6);
    if (!strncmp(p, ",M,", 3)) { char* q = p + 3; if (strncmp(q, injId, strlen(injId)) || q[strlen(injId)] != ',') continue;
      int id, fl, dx, dy; if (sscanf(q, "%d,%d,%d,%d", &id, &fl, &dx, &dy) == 4) inj[w] += std::hypot(dx, dy); continue; }
    if (strncmp(p, ",R,", 3)) continue;
    char* h = strchr(p + 3, ','); if (!h) continue; h++; unsigned char b[64]; int k = 0;
    while (k < 64 && h[0] && h[1] && h[0] != '\r' && h[0] != '\n') { unsigned v; sscanf(h, "%2x", &v); b[k++] = (unsigned char)v; h += 2; }
    if (k < 30 || b[0] != 0x42) continue; reports++;
    if (lastSeq >= 0 && ((lastSeq + 1) & 0xff) != b[1]) gaps++; lastSeq = b[1];
    unsigned btn; memcpy(&btn, b + 2, 4); short x, y; memcpy(&x, b + 24, 2); memcpy(&y, b + 26, 2);
    pad::Counts c = m.step(btn & 0x200000, x, y, t); mod[w] += std::hypot(c.dx, c.dy);
  }
  double tm = 0, ti = 0; for (auto& [w, v] : mod) { double i = inj[w]; tm += v; ti += i; if (v > 50 || i > 50) printf("window %3d s: model %7.0f injected %7.0f  ratio %.3f\n", w * 2, v, i, v > 0 ? i / v : 0); }
  printf("total model %.0f injected %.0f ratio %.3f; reports %d, sequence gaps %d\n", tm, ti, tm > 0 ? ti / tm : 0, reports, gaps);
}
