// Writes build/app.ico (Steamless Controller icon, version A) and preview PNGs of the tray states in build/icons/.
// Sizes 32 px and up: the outlined icon on its dark tile; 16-24 px: the filled drawing on the tile (outlines merge there).
// Build: clang++ -municode tools/mkicon.cpp -lgdiplus -lole32 ; run from the project folder.
#ifndef UNICODE
#define UNICODE
#endif
#include "../src/ui.h"
#include <cstdio>
using namespace ui;

static bool pngClsid(CLSID& id) {
  UINT n = 0, sz = 0; GetImageEncodersSize(&n, &sz); std::vector<BYTE> buf(sz); auto* e = (ImageCodecInfo*)buf.data(); GetImageEncoders(n, sz, e);
  for (UINT i = 0; i < n; i++) if (!wcscmp(e[i].MimeType, L"image/png")) { id = e[i].Clsid; return true; } return false;
}
static std::vector<BYTE> png(Bitmap& b) {
  CLSID id; pngClsid(id); IStream* s = nullptr; CreateStreamOnHGlobal(nullptr, TRUE, &s); b.Save(s, &id, nullptr);
  STATSTG st; s->Stat(&st, STATFLAG_NONAME); std::vector<BYTE> v((size_t)st.cbSize.QuadPart); LARGE_INTEGER z{}; s->Seek(z, STREAM_SEEK_SET, nullptr);
  ULONG rd; s->Read(v.data(), (ULONG)v.size(), &rd); s->Release(); return v;
}
static void appIcon(Bitmap& b, int px) {
  Graphics g(&b); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.Clear(Color(0, 0, 0, 0));
  if (px >= 32) { drawAppIconA(g, (REAL)px); return; }
  GraphicsPath tile; addRoundRect(tile, 0, 0, (REAL)px, (REAL)px, px * 0.23f); SolidBrush tb(cSurface); g.FillPath(&tb, &tile);
  float m = px * 0.06f; drawFilled(g, RectF(m, m, px - 2 * m, px - 2 * m), cText);
}
int wmain() {
  GdiplusSession gs; CreateDirectoryW(L"build\\icons", nullptr);
  const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 256}; std::vector<std::vector<BYTE>> imgs;
  for (int px : sizes) { Bitmap b(px, px, PixelFormat32bppARGB); appIcon(b, px); imgs.push_back(png(b)); }
  FILE* f = _wfopen(L"build\\app.ico", L"wb"); if (!f) return 1;
  WORD hdr[3] = {0, 1, (WORD)imgs.size()}; fwrite(hdr, 2, 3, f); DWORD off = 6 + 16 * (DWORD)imgs.size();
  for (size_t i = 0; i < imgs.size(); i++) { BYTE e[16] = {}; e[0] = sizes[i] >= 256 ? 0 : (BYTE)sizes[i]; e[1] = e[0]; *(WORD*)(e + 4) = 1; *(WORD*)(e + 6) = 32;
    *(DWORD*)(e + 8) = (DWORD)imgs[i].size(); *(DWORD*)(e + 12) = off; off += (DWORD)imgs[i].size(); fwrite(e, 1, 16, f); }
  for (auto& v : imgs) fwrite(v.data(), 1, v.size(), f); fclose(f);
  // previews: app icon sizes and the tray states at 16/20/24/32 on dark and light strips, magnified 4x for checking
  const int ts[] = {16, 20, 24, 32}; const TrayState states[] = {TrayState::Connected, TrayState::Waiting, TrayState::UpdateAvailable, TrayState::Updating};
  for (int light = 0; light < 2; light++) {
    int W = 4 * (16 + 20 + 24 + 32 + 4 * 8), H = 4 * (4 * 40); Bitmap sheet(W / 4, H / 4, PixelFormat32bppARGB); Graphics g(&sheet); g.Clear(Color(light ? 0xFFF3F3F3 : 0xFF1F1F1F));
    int y = 4; for (auto st : states) { int x = 4; for (int px : ts) { HICON h = makeTrayIcon(px, st); Bitmap* bi = Bitmap::FromHICON(h);
        ICONINFO ii; GetIconInfo(h, &ii); BITMAP bm; GetObject(ii.hbmColor, sizeof bm, &bm); Bitmap tmp(px, px, PixelFormat32bppARGB);
        BitmapData d; Rect rc(0, 0, px, px); tmp.LockBits(&rc, ImageLockModeWrite, PixelFormat32bppARGB, &d);
        GetBitmapBits(ii.hbmColor, px * px * 4, d.Scan0); tmp.UnlockBits(&d);  // keep alpha (FromHICON drops it)
        if (light) { // light taskbar: dark glyph, as Windows would need a dark icon there
          for (int yy = 0; yy < px; yy++) for (int xx = 0; xx < px; xx++) { Color c; tmp.GetPixel(xx, yy, &c); if (c.GetA() && c.GetR() > 200 && c.GetG() > 200) tmp.SetPixel(xx, yy, Color(c.GetA(), 26, 27, 30)); } }
        g.DrawImage(&tmp, x, y, px, px); delete bi; DeleteObject(ii.hbmColor); DeleteObject(ii.hbmMask); DestroyIcon(h); x += px + 8; } y += 40; }
    Bitmap big(W, H, PixelFormat32bppARGB); Graphics gb(&big); gb.SetInterpolationMode(InterpolationModeNearestNeighbor); gb.SetPixelOffsetMode(PixelOffsetModeHalf);
    gb.DrawImage(&sheet, 0, 0, W, H); auto v = png(big); FILE* o = _wfopen(light ? L"build\\icons\\tray-light.png" : L"build\\icons\\tray-dark.png", L"wb"); fwrite(v.data(), 1, v.size(), o); fclose(o);
  }
  { Bitmap row(16 + 24 + 32 + 48 + 64 + 256 + 7 * 8, 256 + 16, PixelFormat32bppARGB); Graphics g(&row); g.Clear(Color(0xFF2B2B2B)); int x = 8;
    for (int px : {16, 24, 32, 48, 64, 256}) { Bitmap b(px, px, PixelFormat32bppARGB); appIcon(b, px); g.DrawImage(&b, x, 8, px, px); x += px + 8; }
    auto v = png(row); FILE* o = _wfopen(L"build\\icons\\app.png", L"wb"); fwrite(v.data(), 1, v.size(), o); fclose(o); }
  std::printf("build/app.ico, build/icons/*.png\n"); return 0;
}
