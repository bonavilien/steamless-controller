// Steamless Controller look (validated mockups, 2026-12-04): dark surfaces, accent #4FB3F6, controller icon (silhouette,
// two sticks, two tilted square trackpads). Drawn with GDI+ (part of Windows). Shared by the tray app, settings and tools.
#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include <functional>
#include <memory>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <set>

namespace ui {
using namespace Gdiplus;

inline const wchar_t* kAppName = L"Steamless Controller";
// colors (ARGB)
inline const ARGB cBg = 0xFF0B0C0E, cWindow = 0xFF141518, cSurface = 0xFF16171A, cRaised = 0xFF1F2125, cBorder = 0xFF2A2C31,
                  cLine = 0xFF23252A, cText = 0xFFE8EAED, cBody = 0xFFC9CDD2, cMuted = 0xFFA5ABB3, cDim = 0xFF7A8088,
                  cAccent = 0xFF4FB3F6, cWarn = 0xFFFDBA74, cOnAccent = 0xFF0B0C0E;
inline COLORREF rgb(ARGB c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

struct GdiplusSession { ULONG_PTR tok = 0; GdiplusSession() { GdiplusStartupInput in; GdiplusStartup(&tok, &in, nullptr); } ~GdiplusSession() { GdiplusShutdown(tok); } };

// ---- the controller drawing, in a 96 x 96 box (same coordinates as the mockup SVG)
inline void addBody(GraphicsPath& p) {
  p.StartFigure();
  PointF a(20, 22);
  auto L = [&](float x, float y) { p.AddLine(a, PointF(x, y)); a = PointF(x, y); };
  auto C = [&](float x1, float y1, float x2, float y2, float x, float y) { p.AddBezier(a, PointF(x1, y1), PointF(x2, y2), PointF(x, y)); a = PointF(x, y); };
  L(76, 22); C(84, 22, 87, 27, 89, 34); L(94, 62); C(96, 74, 92, 82, 84, 82); C(79, 82, 77, 77, 74, 72); C(72, 69, 69, 68, 66, 68);
  L(30, 68); C(27, 68, 24, 69, 22, 72); C(19, 77, 17, 82, 12, 82); C(4, 82, 0, 74, 2, 62); L(7, 34); C(9, 27, 12, 22, 20, 22);
  p.CloseFigure();
}
inline void addRoundRect(GraphicsPath& p, float x, float y, float w, float h, float r) {
  p.StartFigure(); float d = 2 * r;
  p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90);
  p.CloseFigure();
}
// trackpads: 22 x 22, radius 6, centered at (33,52) and (63,52), tilted +10 / -10 degrees
inline void addPads(GraphicsPath& p) {
  for (int s : {0, 1}) {
    GraphicsPath r; addRoundRect(r, s ? 52.f : 22.f, 41, 22, 22, 6);
    Matrix m; m.RotateAt(s ? -10.f : 10.f, PointF(s ? 63.f : 33.f, 52)); r.Transform(&m); p.AddPath(&r, FALSE);
  }
}
inline void addSticks(GraphicsPath& p, float r) { for (float x : {37.f, 59.f}) { p.StartFigure(); p.AddEllipse(x - r, 33 - r, 2 * r, 2 * r); } }

// Small / filled version: the silhouette in one color with the sticks and pads cut out.
inline void drawFilled(Graphics& g, const RectF& box, ARGB color) {
  GraphicsState st = g.Save(); float s = box.Width / 96.f;
  g.TranslateTransform(box.X, box.Y + box.Height / 2 - 52 * s); g.ScaleTransform(s, s);  // body spans y 22..82: center it
  GraphicsPath p(FillModeAlternate); addBody(p); addSticks(p, 5); addPads(p);
  SolidBrush b(color); g.FillPath(&b, &p); g.Restore(st);
}
// Large version A: dark tile, outlined body and sticks, accent pads.
inline void drawAppIconA(Graphics& g, float size) {
  GraphicsState st = g.Save(); float s = size / 96.f; g.ScaleTransform(s, s);
  GraphicsPath tile; addRoundRect(tile, 0.5f, 0.5f, 95, 95, 22);
  SolidBrush tb(cSurface); g.FillPath(&tb, &tile); Pen tp(Color(cBorder), 1.f); g.DrawPath(&tp, &tile);
  g.TranslateTransform(9.6f, 6); g.ScaleTransform(0.8f, 0.8f);
  GraphicsPath body; addBody(body); Pen bp(Color(cText), 4.f); bp.SetLineJoin(LineJoinRound); g.DrawPath(&bp, &body);
  GraphicsPath sticks; addSticks(sticks, 4.5f); Pen sp(Color(cText), 3.f); g.DrawPath(&sp, &sticks);
  GraphicsPath pads; addPads(pads); SolidBrush ab(cAccent); g.FillPath(&ab, &pads);
  g.Restore(st);
}

enum class TrayState { Connected, Waiting, UpdateAvailable, Updating };
inline HICON makeTrayIcon(int px, TrayState state) {
  Bitmap bmp(px, px, PixelFormat32bppARGB); Graphics g(&bmp);
  g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.Clear(Color(0, 0, 0, 0));
  ARGB c = state == TrayState::Waiting ? cDim : state == TrayState::Updating ? cAccent : 0xFFFFFFFF;
  drawFilled(g, RectF(0, 0, (REAL)px, (REAL)px), c);
  if (state == TrayState::UpdateAvailable) {  // accent dot, top right, with a clear ring
    float r = px * 0.2f, cx = px - r - 0.5f, cy = r + 0.5f;
    GraphicsPath ring; ring.AddEllipse(cx - r - px * 0.06f, cy - r - px * 0.06f, 2 * (r + px * 0.06f), 2 * (r + px * 0.06f));
    g.SetCompositingMode(CompositingModeSourceCopy); SolidBrush clear(Color(0, 0, 0, 0)); g.FillPath(&clear, &ring);
    g.SetCompositingMode(CompositingModeSourceOver); SolidBrush dot(cAccent); g.FillEllipse(&dot, cx - r, cy - r, 2 * r, 2 * r);
  }
  HICON h = nullptr; bmp.GetHICON(&h); return h;
}

// ---- window helpers
inline void darkFrame(HWND h, bool round = true) {
  BOOL dark = TRUE; DwmSetWindowAttribute(h, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
  if (round) { int pref = 2 /*DWMWCP_ROUND*/; DwmSetWindowAttribute(h, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &pref, sizeof pref); }
  COLORREF border = rgb(cBorder); DwmSetWindowAttribute(h, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof border);
  COLORREF cap = rgb(cWindow); DwmSetWindowAttribute(h, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof cap);
}
inline float dpiScale(HWND h) { UINT d = h ? GetDpiForWindow(h) : GetDpiForSystem(); return d / 96.f; }
// Fonts: Segoe UI Variable (Windows 11) with Segoe UI as fallback. size in pixels.
inline std::unique_ptr<Font> font(float px, bool semibold = false, bool display = false) {
  const wchar_t* faces[3] = {semibold ? (display ? L"Segoe UI Variable Display Semibold" : L"Segoe UI Variable Text Semibold") : (display ? L"Segoe UI Variable Display" : L"Segoe UI Variable Text"),
                             semibold ? L"Segoe UI Semibold" : L"Segoe UI", L"Arial"};
  for (auto f : faces) { FontFamily fam(f); if (fam.IsAvailable()) return std::make_unique<Font>(&fam, px, FontStyleRegular, UnitPixel); }
  return std::make_unique<Font>(FontFamily::GenericSansSerif(), px, semibold ? FontStyleBold : FontStyleRegular, UnitPixel);
}
inline void text(Graphics& g, const std::wstring& s, const Font& f, ARGB c, const RectF& r, StringAlignment ha = StringAlignmentNear, StringAlignment va = StringAlignmentNear) {
  SolidBrush b(c); StringFormat sf; sf.SetAlignment(ha); sf.SetLineAlignment(va); sf.SetTrimming(StringTrimmingNone); g.DrawString(s.c_str(), -1, &f, r, &sf, &b);
}
// One line, cut with an ellipsis when it does not fit
inline void textFit(Graphics& g, const std::wstring& s, const Font& f, ARGB c, const RectF& r, StringAlignment ha = StringAlignmentNear) {
  SolidBrush b(c); StringFormat sf; sf.SetAlignment(ha); sf.SetLineAlignment(StringAlignmentCenter); sf.SetFormatFlags(StringFormatFlagsNoWrap); sf.SetTrimming(StringTrimmingEllipsisCharacter);
  g.DrawString(s.c_str(), -1, &f, r, &sf, &b);
}
// Breaks lines at spaces only (GDI+ also breaks after hyphens, which splits "USB-C").
inline std::wstring wrap(Graphics& g, const std::wstring& s, const Font& f, float width) {
  std::wstring out, line; size_t p = 0; StringFormat sf; sf.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsMeasureTrailingSpaces);
  auto w = [&](const std::wstring& t) { RectF r; g.MeasureString(t.c_str(), -1, &f, PointF(0, 0), &sf, &r); return r.Width; };
  while (p <= s.size()) { size_t q = s.find(L' ', p); std::wstring word = s.substr(p, q == std::wstring::npos ? std::wstring::npos : q - p);
    std::wstring cand = line.empty() ? word : line + L" " + word;
    if (!line.empty() && w(cand) > width) { out += line + L"\n"; line = word; } else line = cand;
    if (q == std::wstring::npos) break; p = q + 1; }
  return out + line;
}
inline SizeF measure(Graphics& g, const std::wstring& s, const Font& f, float width = 10000) {
  RectF out; StringFormat sf; g.MeasureString(s.c_str(), -1, &f, RectF(0, 0, width, 10000), &sf, &out); return SizeF(out.Width, out.Height);
}
inline void fillRound(Graphics& g, const RectF& r, float rad, ARGB c) { GraphicsPath p; addRoundRect(p, r.X, r.Y, r.Width, r.Height, rad); SolidBrush b(c); g.FillPath(&b, &p); }
inline void strokeRound(Graphics& g, const RectF& r, float rad, ARGB c, float w = 1) { GraphicsPath p; addRoundRect(p, r.X, r.Y, r.Width, r.Height, rad); Pen pen(Color(c), w); g.DrawPath(&pen, &p); }

// ---- motion
inline double nowMs() { static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }
inline bool reducedMotion() { BOOL on = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0); return !on; }
inline float easeOut(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }      // cubic
inline float easeInOut(float t) { t = std::clamp(t, 0.f, 1.f); return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2; }
// value that glides toward its target, frame-rate independent (tau: ms to cover ~63% of the gap)
struct Glide { float v = 0, target = 0; double last = 0;
  bool step(float tau = 60) { double n = nowMs(); float dt = last ? std::min(34.f, (float)(n - last)) : 16;  // a new motion starts from its first frame, not from the idle gap last = n; if (reducedMotion()) { v = target; return false; }
    v += (target - v) * (1 - std::exp(-dt / tau)); if (std::fabs(target - v) < 0.002f) { v = target; return false; } return true; } };
// Frames paced by the compositor: one kFrameMsg per screen refresh to each window that animates, instead of a
// 15.6 ms timer that beats against the refresh rate (uneven steps). Handle kFrameMsg: frameDone(h), step, paint now.
const UINT kFrameMsg = WM_APP + 40;
namespace frames_ {
  inline std::mutex m; inline std::condition_variable cv; inline std::set<HWND> live, posted; inline bool thread = false;
  inline void loop() {
    for (;;) {
      { std::unique_lock<std::mutex> l(m); cv.wait(l, [] { return !live.empty(); }); }
      if (FAILED(DwmFlush())) Sleep(8);
      std::lock_guard<std::mutex> l(m);
      for (auto it = live.begin(); it != live.end();) {
        if (!IsWindow(*it)) { posted.erase(*it); it = live.erase(it); continue; }
        if (!posted.count(*it)) { posted.insert(*it); PostMessageW(*it, kFrameMsg, 0, 0); } ++it;
      }
    }
  }
}
inline void frameStart(HWND h) {
  std::lock_guard<std::mutex> l(frames_::m); frames_::live.insert(h);
  if (!frames_::thread) { frames_::thread = true; std::thread(frames_::loop).detach(); } frames_::cv.notify_one();
}
inline void frameStop(HWND h) { std::lock_guard<std::mutex> l(frames_::m); frames_::live.erase(h); }
inline void frameDone(HWND h) { std::lock_guard<std::mutex> l(frames_::m); frames_::posted.erase(h); }
inline void paintNow(HWND h) { RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE); }

// Draws an opaque layer (rendered on the same background) with an alpha: the same as fading its content, ClearType kept.
inline void drawFaded(Graphics& g, Bitmap& layer, float x, float y, float w, float h, float alpha) {
  ColorMatrix cm = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, alpha, 0}, {0, 0, 0, 0, 1}}};
  ImageAttributes ia; ia.SetColorMatrix(&cm); g.DrawImage(&layer, RectF(x, y, w, h), 0, 0, (REAL)layer.GetWidth(), (REAL)layer.GetHeight(), UnitPixel, &ia);
}

// ---- illustrations (our own drawings: our silhouette, tilted pads, no Steam logo)
// Controller seen from the front, in the 96 box of the icon (body spans y 22..82). lw: line width in pixels at scale s.
// portGlow 0..1 lights the USB-C port on the top edge.
inline void drawControllerArt(Graphics& g, float x, float y, float s, ARGB line, ARGB fill, ARGB accent, float lw = 1.6f, float portGlow = 0) {
  GraphicsState st = g.Save(); g.TranslateTransform(x, y); g.ScaleTransform(s, s); const float w = lw / s;
  Pen p(Color(line), w); p.SetLineJoin(LineJoinRound); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
  GraphicsPath body; addBody(body); SolidBrush bf(fill); g.FillPath(&bf, &body); g.DrawPath(&p, &body);
  // trackpads, tinted with the accent (the part this controller is known for)
  GraphicsPath pads; addPads(pads); SolidBrush pf(Color(46, (accent >> 16) & 255, (accent >> 8) & 255, accent & 255)); g.FillPath(&pf, &pads);
  Pen pp(Color(accent), w); pp.SetLineJoin(LineJoinRound); g.DrawPath(&pp, &pads);
  for (float sx : {37.f, 59.f}) { g.DrawEllipse(&p, sx - 6.5f, 33 - 6.5f, 13.f, 13.f); g.DrawEllipse(&p, sx - 3.6f, 33 - 3.6f, 7.2f, 7.2f); }  // sticks
  { GraphicsPath d; float cx = 16.5f, cy = 37, a = 5.6f, b = 1.9f;  // d-pad: a plus with rounded ends
    PointF pts[] = {{cx - b, cy - a}, {cx + b, cy - a}, {cx + b, cy - b}, {cx + a, cy - b}, {cx + a, cy + b}, {cx + b, cy + b}, {cx + b, cy + a}, {cx - b, cy + a}, {cx - b, cy + b}, {cx - a, cy + b}, {cx - a, cy - b}, {cx - b, cy - b}};
    d.AddPolygon(pts, 12); g.DrawPath(&p, &d); }
  for (auto o : {PointF(0, -5), PointF(5, 0), PointF(0, 5), PointF(-5, 0)}) g.DrawEllipse(&p, 79.5f + o.X - 2.3f, 37 + o.Y - 2.3f, 4.6f, 4.6f);  // face buttons
  for (float mx : {27.f, 69.f}) { GraphicsPath m; addRoundRect(m, mx - 3, 26.2f, 6, 2.4f, 1.2f); g.DrawPath(&p, &m); }  // menu buttons
  g.DrawEllipse(&p, 46.f, 26.5f, 4.f, 4.f);  // centre button (a plain circle)
  { GraphicsPath port; addRoundRect(port, 44, 20.6f, 8, 2.8f, 1.4f); SolidBrush pb(fill); g.FillPath(&pb, &port); g.DrawPath(&p, &port);
    if (portGlow > 0) { SolidBrush gb(Color((BYTE)(255 * std::min(portGlow, 1.f)), (accent >> 16) & 255, (accent >> 8) & 255, accent & 255)); g.FillPath(&gb, &port); } }
  g.Restore(st);
}
// The Puck: a small rounded block with a status light and its USB-C plug on the left. (x, y) = top-left, size 58 x 30.
inline void drawPuckArt(Graphics& g, float x, float y, ARGB line, ARGB fill, ARGB accent, float lw = 1.6f, float light = 1) {
  GraphicsPath b; addRoundRect(b, x, y, 58, 30, 11); SolidBrush bf(fill); g.FillPath(&bf, &b); Pen p(Color(line), lw); g.DrawPath(&p, &b);
  GraphicsPath top; addRoundRect(top, x + 8, y + 7, 42, 7, 3.5f); Pen tp(Color(0x66000000 | (line & 0xFFFFFF)), lw); g.DrawPath(&tp, &top);  // top groove
  SolidBrush led(Color((BYTE)(90 + 165 * std::clamp(light, 0.f, 1.f)), (accent >> 16) & 255, (accent >> 8) & 255, accent & 255)); g.FillEllipse(&led, x + 46, y + 19.5f, 4.5f, 4.5f);
}
// A USB-C plug drawn pointing down, its tip ending at (x, y).
inline void drawPlugDown(Graphics& g, float x, float y, ARGB line, ARGB fill, float lw = 1.6f) {
  Pen p(Color(line), lw); p.SetLineJoin(LineJoinRound);
  GraphicsPath tip; addRoundRect(tip, x - 4.5f, y - 6, 9, 6.5f, 2); SolidBrush tf(fill); g.FillPath(&tf, &tip); g.DrawPath(&p, &tip);
  GraphicsPath body; addRoundRect(body, x - 6.5f, y - 21, 13, 15.5f, 4); g.FillPath(&tf, &body); g.DrawPath(&p, &body);
  g.DrawLine(&p, x - 2.5f, y - 15, x + 2.5f, y - 15);  // grip line
}
inline void drawPlugLeft(Graphics& g, float x, float y, ARGB line, ARGB fill, float lw = 1.6f) {  // tip ending at (x, y), pointing left
  Pen p(Color(line), lw); p.SetLineJoin(LineJoinRound); SolidBrush tf(fill);
  GraphicsPath tip; addRoundRect(tip, x - 0.5f, y - 4.5f, 6.5f, 9, 2); g.FillPath(&tf, &tip); g.DrawPath(&p, &tip);
  GraphicsPath body; addRoundRect(body, x + 5.5f, y - 6.5f, 15.5f, 13, 4); g.FillPath(&tf, &body); g.DrawPath(&p, &body);
  g.DrawLine(&p, x + 15, y - 2.5f, x + 15, y + 2.5f);
}
// Points along a path, for things that travel along a cable. t in 0..1 of its length.
inline PointF pointAlong(const GraphicsPath& path, float t) {
  GraphicsPath f; f.AddPath(&path, FALSE); f.Flatten(nullptr, 0.25f); int n = f.GetPointCount(); if (n < 2) return PointF();
  std::vector<PointF> pts(n); f.GetPathPoints(pts.data(), n); std::vector<float> len(n, 0);
  for (int i = 1; i < n; i++) len[i] = len[i - 1] + std::hypot(pts[i].X - pts[i - 1].X, pts[i].Y - pts[i - 1].Y);
  float want = std::clamp(t, 0.f, 1.f) * len[n - 1]; for (int i = 1; i < n; i++) if (len[i] >= want) { float k = (want - len[i - 1]) / std::max(0.001f, len[i] - len[i - 1]);
      return PointF(pts[i - 1].X + (pts[i].X - pts[i - 1].X) * k, pts[i - 1].Y + (pts[i].Y - pts[i - 1].Y) * k); }
  return pts[n - 1];
}

}  // namespace ui
