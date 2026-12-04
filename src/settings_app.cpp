// Steamless Controller settings (mockup "Settings", validated 2026-12-04): dark window, sections in a sidebar, every
// change written to config\layout.ini at once (the running app reloads it within a second). Edits the file in place, so
// comments and unknown lines stay. Drawn with GDI+ (src/ui.h).
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#include "ui.h"
#include "keys.h"
#include <shellscalingapi.h>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
using namespace Gdiplus;
using namespace ui;

// ---- layout.ini, edited line by line
static std::wstring gPath, gBin; static std::vector<std::string> gLines;
static std::string trim(std::string s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
static std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }
static void loadFile() {
  gLines.clear(); FILE* f = _wfopen(gPath.c_str(), L"rb"); if (!f) return; char b[1024];
  while (fgets(b, sizeof b, f)) { std::string s = b; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); gLines.push_back(s); } fclose(f);
}
static void saveFile() { FILE* f = _wfopen(gPath.c_str(), L"wb"); if (!f) return; for (auto& l : gLines) { fputs(l.c_str(), f); fputs("\r\n", f); } fclose(f); }
static int findKey(const std::string& key) {
  for (size_t i = 0; i < gLines.size(); i++) { std::string s = gLines[i]; size_t h = s.find('#'); if (h != std::string::npos) s.resize(h);
    size_t eq = s.find('='); if (eq != std::string::npos && upper(trim(s.substr(0, eq))) == key) return (int)i; } return -1;
}
static std::string get(const std::string& key, const std::string& def = "") {
  int i = findKey(key); if (i < 0) return def; std::string s = gLines[i]; size_t h = s.find('#'); if (h != std::string::npos) s.resize(h); return trim(s.substr(s.find('=') + 1));
}
static void set(const std::string& key, const std::string& v) {
  int i = findKey(key);
  if (i < 0) gLines.push_back(key + " = " + v);
  else { std::string& s = gLines[i]; size_t eq = s.find('='), h = s.find('#'); std::string comment = h == std::string::npos ? "" : s.substr(h);
    std::string line = s.substr(0, eq + 1) + " " + v; if (!comment.empty()) { size_t col = std::max(line.size() + 1, h); line += std::string(col - line.size(), ' ') + comment; } s = line; }
  saveFile();
}

// ---- options shown for each kind of input (labels in Steam's words where Steam has one)
struct Opt { const wchar_t* label; const char* value; };
static const std::vector<Opt> kButtonOpts = {{L"None", "none"}, {L"A button", "pad:A"}, {L"B button", "pad:B"}, {L"X button", "pad:X"}, {L"Y button", "pad:Y"},
  {L"Left bumper", "pad:LB"}, {L"Right bumper", "pad:RB"}, {L"Left trigger", "pad:LT"}, {L"Right trigger", "pad:RT"}, {L"Left stick click", "pad:L3"}, {L"Right stick click", "pad:R3"},
  {L"Start", "pad:START"}, {L"Back", "pad:BACK"}, {L"Guide", "pad:GUIDE"}, {L"D-pad up", "pad:UP"}, {L"D-pad down", "pad:DOWN"}, {L"D-pad left", "pad:LEFT"}, {L"D-pad right", "pad:RIGHT"},
  {L"Left mouse click", "mouse:LEFT"}, {L"Right mouse click", "mouse:RIGHT"}, {L"Middle mouse click", "mouse:MIDDLE"}, {L"Mouse back", "mouse:BACK"}, {L"Mouse forward", "mouse:FORWARD"}};
static const std::vector<Opt> kStickOpts = {{L"Left stick", "pad:LSTICK"}, {L"Right stick", "pad:RSTICK"}, {L"None", "none"}};
static const std::vector<Opt> kTriggerOpts = {{L"Left trigger", "pad:LT"}, {L"Right trigger", "pad:RT"}, {L"None", "none"}};
static const std::vector<Opt> kRpadOpts = {{L"Mouse", "mouse"}, {L"None", "none"}};
static const std::vector<Opt> kLpadOpts = {{L"D-pad", "dpad"}, {L"None", "none"}};
static std::wstring labelOf(const std::vector<Opt>& opts, const std::string& v) {  // "pad:LT + pad:X" -> "Left trigger + X button"
  std::wstring out; size_t p = 0; std::string s = v.empty() ? "none" : v;
  while (p <= s.size()) { size_t q = s.find('+', p); std::string part = trim(s.substr(p, q == std::string::npos ? std::string::npos : q - p)); std::wstring l;
    for (auto& o : opts) if (upper(o.value) == upper(part)) l = o.label;
    if (l.empty() && upper(part).rfind("KEY:", 0) == 0) { UINT vk = keys::vkOf(upper(part.substr(4))); if (vk) l = keys::labelOf(vk); }
    if (l.empty()) l = std::wstring(part.begin(), part.end());
    out += (out.empty() ? L"" : L" + ") + l; if (q == std::string::npos) break; p = q + 1; }
  return out;
}

// ---- the page model: rebuilt for each paint
enum class W { Heading, Select, Segment, Slider, Switch, Card, Button, Note };
struct Row { W kind; std::wstring label; std::string key; const std::vector<Opt>* opts = nullptr; int lo = 0, hi = 0, def = 0; };
static const wchar_t* kSections[] = {L"Controller", L"Buttons", L"Sticks", L"Trackpads", L"Updates"};
static int gSection = 0;
static std::vector<Row> page() {
  auto H = [](const wchar_t* t) { return Row{W::Heading, t}; };
  auto S = [](const wchar_t* l, const char* k, const std::vector<Opt>& o) { return Row{W::Select, l, k, &o}; };
  auto R = [](const wchar_t* l, const char* k, int lo, int hi, int def) { return Row{W::Slider, l, k, nullptr, lo, hi, def}; };
  switch (gSection) {
    case 0: return {{W::Card}, H(L"General"), {W::Switch, L"Haptics", "HAPTICS"}, {W::Switch, L"Start at sign-in", "@autostart"}};
    case 1: return {H(L"Face buttons"), S(L"A", "A", kButtonOpts), S(L"B", "B", kButtonOpts), S(L"X", "X", kButtonOpts), S(L"Y", "Y", kButtonOpts),
      H(L"D-pad"), S(L"Up", "UP", kButtonOpts), S(L"Down", "DOWN", kButtonOpts), S(L"Left", "LEFT", kButtonOpts), S(L"Right", "RIGHT", kButtonOpts),
      H(L"Shoulders"), S(L"Left bumper", "LB", kButtonOpts), S(L"Right bumper", "RB", kButtonOpts), S(L"Left trigger full pull", "LT_CLICK", kButtonOpts), S(L"Right trigger full pull", "RT_CLICK", kButtonOpts),
      H(L"Stick clicks"), S(L"Left stick click", "L3", kButtonOpts), S(L"Right stick click", "R3", kButtonOpts),
      H(L"Menu buttons"), S(L"Left menu button", "MENU", kButtonOpts), S(L"Right menu button", "VIEW", kButtonOpts), S(L"Steam button", "STEAM", kButtonOpts), S(L"Quick access button", "QAM", kButtonOpts),
      H(L"Rear buttons"), S(L"Upper left (L4)", "L4", kButtonOpts), S(L"Lower left (L5)", "L5", kButtonOpts), S(L"Upper right (R4)", "R4", kButtonOpts), S(L"Lower right (R5)", "R5", kButtonOpts)};
    case 2: return {H(L"Left stick"), S(L"Output", "LSTICK", kStickOpts), R(L"Dead zone", "LSTICK.DEADZONE", 0, 16000, 0), R(L"Outer edge", "LSTICK.OUTER", 16000, 32767, 32767),
      H(L"Right stick"), S(L"Output", "RSTICK", kStickOpts), R(L"Dead zone", "RSTICK.DEADZONE", 0, 16000, 0), R(L"Outer edge", "RSTICK.OUTER", 16000, 32767, 32767),
      H(L"Triggers"), S(L"Left trigger", "LTRIGGER", kTriggerOpts), S(L"Right trigger", "RTRIGGER", kTriggerOpts)};
    case 3: return {H(L"Trackpads"), S(L"Right trackpad", "RPAD", kRpadOpts), S(L"Left trackpad", "LPAD", kLpadOpts), {W::Segment, L"Pad click", "PADCLICK"}, R(L"Click pressure", "PADCLICK.THRESHOLD", 1000, 12000, 4096),
      H(L"Clicks"), S(L"Right pad click", "RPAD_CLICK", kButtonOpts), S(L"Left pad click", "LPAD_CLICK", kButtonOpts)};
    default: return {H(L"Firmware"), {W::Button, L"Steam Controller and Puck", "@check"}, {W::Switch, L"Download updates from Valve", "@download"}};
  }
}

// ---- app state that is not in layout.ini
static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static bool autostart() { wchar_t b[1024]; DWORD n = sizeof b; return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Steamless Controller", RRF_RT_REG_SZ, nullptr, b, &n) == ERROR_SUCCESS; }
static void setAutostart(bool on) {
  HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
  if (on) { std::wstring v = L"\"" + gBin + L"\\Steamless Controller.exe\""; RegSetValueExW(k, L"Steamless Controller", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2)); }
  else RegDeleteValueW(k, L"Steamless Controller"); RegCloseKey(k);
}
static std::wstring root() { return gBin.substr(0, gBin.find_last_of(L'\\')); }
static bool downloads() { return GetFileAttributesW((root() + L"\\updater\\no-download").c_str()) == INVALID_FILE_ATTRIBUTES; }
static void setDownloads(bool on) {
  std::wstring f = root() + L"\\updater\\no-download";
  if (on) DeleteFileW(f.c_str()); else { CreateDirectoryW((root() + L"\\updater").c_str(), nullptr); HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
}
static std::wstring appStatus() {  // the running app's tray window title: "connected", "waiting" or "updating"
  HWND t = FindWindowW(L"SteamlessControllerTray", nullptr); if (!t) return L"";
  wchar_t b[64] = {}; GetWindowTextW(t, b, 64); return b;
}
static bool switchOn(const Row& r) { return r.key == "@autostart" ? autostart() : r.key == "@download" ? downloads() : upper(get(r.key, "on")) != "OFF"; }
static void toggle(const Row& r) {
  bool on = !switchOn(r);
  if (r.key == "@autostart") setAutostart(on); else if (r.key == "@download") setDownloads(on); else set(r.key, on ? "on" : "off");
}
static int sliderValue(const Row& r) { std::string v = get(r.key); return v.empty() ? r.def : std::clamp(atoi(v.c_str()), r.lo, r.hi); }

// ---- window
static HWND gMain, gPop; static float gScroll = 0, gContentH = 0; static std::wstring gStatus;
struct Hit { RectF rc; int row; int part; };  // part: 0 control, 1 / 2 segment halves, 10 nav
static std::vector<Hit> gHits; static int gHotRow = -1, gHotPart = -1, gDragRow = -1; static int gDragValue = 0;
static const float kNavW = 190, kWinW = 760, kWinH = 640, kRowH = 52, kCtlW = 200, kBindCtlW = 260;
static float scaleOf(HWND h) { return GetDpiForWindow(h) / 96.f; }

// ---- motion: the nav highlight slides, switches and the segmented control glide, hovers fade, a section fades and
// rises in, scrolling eases. All of it is skipped when Windows "Animation effects" is off.
#include <map>
static Glide gNavY, gNavHover[5], gRowHover[64], gSeg, gScrollG; static std::map<std::string, Glide> gKnob; static double gEnterT0 = 0;
static ARGB mix(ARGB a, ARGB b, float t) {
  auto ch = [&](int sh) { return (ARGB)std::lround(((a >> sh) & 255) + ((((b >> sh) & 255) - (float)((a >> sh) & 255)) * std::clamp(t, 0.f, 1.f))); };
  return ch(24) << 24 | ch(16) << 16 | ch(8) << 8 | ch(0);
}
static void kick() { frameStart(gMain); }
static void enterSection(int s) { gSection = s; gScroll = 0; gScrollG.v = gScrollG.target = 0; gEnterT0 = nowMs(); for (auto& g : gRowHover) g.v = g.target = 0; gKnob.clear(); gSeg.last = 0; kick(); }
static bool stepAll() {
  bool busy = gNavY.step(55); busy |= gSeg.step(55); busy |= gScrollG.step(70);
  for (auto& g : gNavHover) busy |= g.step(45); for (auto& g : gRowHover) busy |= g.step(45); for (auto& kv : gKnob) busy |= kv.second.step(55);
  return busy || (!reducedMotion() && nowMs() - gEnterT0 < 360);
}

static const wchar_t* gDemoOut = nullptr;  // --demo: render to this PNG
static void savePng(HBITMAP bmp, const wchar_t* path) {
  UINT n = 0, sz = 0; GetImageEncodersSize(&n, &sz); std::vector<BYTE> buf(sz); auto* e = (ImageCodecInfo*)buf.data(); GetImageEncoders(n, sz, e);
  for (UINT i = 0; i < n; i++) if (!wcscmp(e[i].MimeType, L"image/png")) { Bitmap b(bmp, nullptr); b.Save(path, &e[i].Clsid, nullptr); }
}
static void paintMain(HWND h) {
  PAINTSTRUCT ps{}; RECT rc; GetClientRect(h, &rc); HDC dc = gDemoOut ? GetDC(nullptr) : BeginPaint(h, &ps); const float s = scaleOf(h), W = rc.right / s, Hh = rc.bottom / s;
  HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ old = SelectObject(mem, bmp);
  {
    Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.Clear(Color(cWindow)); g.ScaleTransform(s, s); gHits.clear();
    auto f12 = font(12), f12b = font(12, true), f13 = font(13), f13b = font(13, true), f14 = font(14), f14b = font(14, true), f20 = font(20, true, true);
    // sidebar
    SolidBrush nav(0xFF111214), line(cLine); g.FillRectangle(&nav, 0.f, 0.f, kNavW, Hh); g.FillRectangle(&line, kNavW - 1, 0.f, 1.f, Hh);
    drawFilled(g, RectF(20, 18, 18, 18), cText); text(g, L"Steamless", *f13b, cText, RectF(46, 16, 140, 22), StringAlignmentNear, StringAlignmentCenter);
    gNavY.target = gSection * 38.f; if ((!gNavY.last && gNavY.v == 0) || gDemoOut) gNavY.v = gNavY.target;
    for (int i = 0; i < 5; i++) { RectF r(10, 54 + i * 38.f, kNavW - 20, 36); gNavHover[i].target = gHotPart == 10 && gHotRow == i && i != gSection ? 1.f : 0.f;
      if (gNavHover[i].v > 0.01f) fillRound(g, r, 8, mix(0xFF111214, 0xFF18191C, gNavHover[i].v)); }
    fillRound(g, RectF(10, 54 + gNavY.v, kNavW - 20, 36), 8, cRaised);  // the highlight slides between sections
    for (int i = 0; i < 5; i++) { RectF r(10, 54 + i * 38.f, kNavW - 20, 36); float closeness = std::clamp(1 - std::fabs(gNavY.v - i * 38.f) / 38.f, 0.f, 1.f);
      text(g, kSections[i], *f13, mix(mix(cMuted, cBody, gNavHover[i].v), cText, closeness), RectF(r.X + 10, r.Y, r.Width - 20, r.Height), StringAlignmentNear, StringAlignmentCenter);
      gHits.push_back({r, i, 10}); }
    // main column: drawn on its own layer, which fades and rises in when the section changes
    const float enter = reducedMotion() || gDemoOut ? 1.f : easeOut((float)(nowMs() - gEnterT0) / 340.f);
    // Settled: the column is drawn straight into the frame. Entering: it is drawn once into a cached layer, and each
    // frame only blends that layer (GDI AlphaBlend), so the motion costs about a millisecond a frame.
    static HDC layDC = nullptr; static HBITMAP layBmp = nullptr; static int layW = 0, layH = 0; static double layT0 = -1; static std::vector<Hit> layHits;
    const bool entering = enter < 1;
    if (entering && (layT0 != gEnterT0 || layW != rc.right || layH != rc.bottom)) {
      if (!layDC) layDC = CreateCompatibleDC(dc);
      if (layW != rc.right || layH != rc.bottom) { if (layBmp) DeleteObject(layBmp); layBmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); SelectObject(layDC, layBmp); layW = rc.right; layH = rc.bottom; }
      layT0 = gEnterT0; layHits.clear();
    } else if (entering) { for (auto& hh : layHits) gHits.push_back(hh); }
    const bool drawCol = !entering || layHits.empty();
    if (drawCol) {
    const size_t hitsBefore = gHits.size();
    std::unique_ptr<Graphics> lgp(entering ? new Graphics(layDC) : nullptr); Graphics& lg = entering ? *lgp : g;
    if (entering) { lg.SetSmoothingMode(SmoothingModeAntiAlias); lg.SetPixelOffsetMode(PixelOffsetModeHalf); lg.SetTextRenderingHint(TextRenderingHintClearTypeGridFit); lg.Clear(Color(cWindow)); lg.ScaleTransform(s, s); }
    {
    Graphics& g = lg; GraphicsState colState = g.Save();
    const float X = kNavW + 32, CW = W - X - 32; g.SetClip(RectF(kNavW, 0, W - kNavW, Hh));
    gScrollG.target = gScroll; const float scroll = gDemoOut ? gScroll : gScrollG.v;
    float y = 28 - scroll; text(g, kSections[gSection], *f20, cText, RectF(X, y, CW, 30)); y += 30 + 18;
    auto rows = page();
    for (size_t i = 0; i < rows.size(); i++) { const Row& r = rows[i];
      const bool hot = gHotRow == (int)i && gHotPart != 10; if (i < 64) gRowHover[i].target = hot ? 1.f : 0.f; const float hv = i < 64 ? gRowHover[i].v : 0; const bool last = i + 1 == rows.size() || rows[i + 1].kind == W::Heading;
      if (r.kind == W::Heading) { if (i) y += 22;
        std::wstring up = r.label; for (auto& c : up) c = towupper(c); text(g, up, *f12b, cMuted, RectF(X, y, CW, 18)); y += 24; continue; }
      if (r.kind == W::Card) {
        RectF c(X, y, CW, 72); fillRound(g, c, 10, 0xFF18191C); strokeRound(g, c, 10, cBorder);
        std::wstring st = gStatus; bool on = st == L"connected" || st == L"updating";
        SolidBrush dot(on ? cAccent : cDim); g.FillEllipse(&dot, c.X + 18, c.Y + 22, 8.f, 8.f);
        text(g, L"Steam Controller", *f14b, cText, RectF(c.X + 34, c.Y + 15, CW - 60, 22));
        text(g, st.empty() ? L"Steamless Controller is not running" : st == L"updating" ? L"Updating firmware" : on ? L"Connected through the Puck" : L"Not connected", *f12, cMuted, RectF(c.X + 18, c.Y + 40, CW - 36, 18));
        drawControllerArt(g, c.X + CW - 18 - 96 * 0.62f, c.Y + 36 - 52 * 0.62f, 0.62f, on ? cBody : cDim, 0xFF18191C, on ? cAccent : cDim, 1.3f);
        y += 72 + 4; continue; }
      RectF rowRc(X, y, CW, kRowH); text(g, r.label, *f14, cText, RectF(X, y, CW - kCtlW - 16, kRowH), StringAlignmentNear, StringAlignmentCenter);
      const float cx = X + CW;  // controls are right-aligned
      if (r.kind == W::Select) {
        const float bw = r.opts == &kButtonOpts ? kBindCtlW : kCtlW; std::wstring v = labelOf(*r.opts, get(r.key, "none")); RectF b(cx - bw, y + 9, bw, 34);
        fillRound(g, b, 8, mix(cRaised, 0xFF27292E, hv)); strokeRound(g, b, 8, mix(0xFF2F3237, 0xFF3D4047, hv));
        textFit(g, v, *f13, v == L"None" ? cMuted : cText, RectF(b.X + 12, b.Y, b.Width - 36, b.Height));
        Pen ch(Color(cMuted), 1.5f); ch.SetStartCap(LineCapRound); ch.SetEndCap(LineCapRound); ch.SetLineJoin(LineJoinRound);
        PointF pts[] = {{b.X + b.Width - 21, b.Y + 15}, {b.X + b.Width - 16.5f, b.Y + 19.5f}, {b.X + b.Width - 12, b.Y + 15}}; g.DrawLines(&ch, pts, 3);
        gHits.push_back({b, (int)i, 0});
      } else if (r.kind == W::Segment) {
        bool pressure = upper(get(r.key, "pressure")) != "SWITCH"; auto wp = measure(g, L"Pressure", *f13).Width + 24, ws = measure(g, L"Switch", *f13).Width + 24;
        RectF b(cx - wp - ws - 6, y + 9, wp + ws + 6, 34); fillRound(g, b, 8, cRaised); strokeRound(g, b, 8, 0xFF2F3237);
        RectF a1(b.X + 3, b.Y + 3, wp, 28), a2(b.X + 3 + wp, b.Y + 3, ws, 28); gSeg.target = pressure ? 0.f : 1.f; if (!gSeg.last) gSeg.v = gSeg.target; fillRound(g, RectF(a1.X + (a2.X - a1.X) * gSeg.v, a1.Y, a1.Width + (a2.Width - a1.Width) * gSeg.v, 28), 6, 0xFF2C2F34);
        text(g, L"Pressure", *f13, mix(cText, cMuted, gSeg.v), a1, StringAlignmentCenter, StringAlignmentCenter); text(g, L"Switch", *f13, mix(cMuted, cText, gSeg.v), a2, StringAlignmentCenter, StringAlignmentCenter);
        gHits.push_back({a1, (int)i, 1}); gHits.push_back({a2, (int)i, 2});
      } else if (r.kind == W::Slider) {
        int v = gDragRow == (int)i ? gDragValue : sliderValue(r); float tw = kCtlW - 52, tx = cx - kCtlW, ty = y + kRowH / 2;
        float t = (v - r.lo) / float(r.hi - r.lo); fillRound(g, RectF(tx, ty - 2, tw, 4), 2, cLine); fillRound(g, RectF(tx, ty - 2, std::max(4.f, tw * t), 4), 2, cAccent);
        float grow = gDragRow == (int)i ? 1.f : hv; SolidBrush th(mix(cText, 0xFFFFFFFF, grow)); float kr = 8 + 1.5f * grow; g.FillEllipse(&th, tx + tw * t - kr, ty - kr, 2 * kr, 2 * kr);
        text(g, std::to_wstring(v), *f13, cMuted, RectF(cx - 46, y, 46, kRowH), StringAlignmentFar, StringAlignmentCenter);
        gHits.push_back({RectF(tx - 8, y + 8, tw + 16, kRowH - 16), (int)i, 0});
      } else if (r.kind == W::Switch) {
        bool on = switchOn(r); RectF b(cx - 40, y + 15, 40, 22); Glide& kn = gKnob[r.key]; kn.target = on ? 1.f : 0.f; if (!kn.last) kn.v = kn.target; const float k01 = kn.v;
        fillRound(g, b, 11, mix(mix(0xFF2C2F34, 0xFF34373D, hv), cAccent, k01));
        SolidBrush k(mix(cMuted, cOnAccent, k01)); float kw = 16 + 3 * hv * (1 - std::fabs(k01 * 2 - 1)); g.FillEllipse(&k, b.X + 3 + 18 * k01 - (kw - 16) / 2, b.Y + 3, kw, 16.f);
        gHits.push_back({RectF(b.X - 6, y + 8, 52, kRowH - 16), (int)i, 0});
      } else if (r.kind == W::Button) {
        std::wstring l = L"Check for updates"; float bw = measure(g, l, *f13).Width + 32; RectF b(cx - bw, y + 8, bw, 36);
        if (hv > 0.01f) fillRound(g, b, 8, mix(cWindow, cRaised, hv)); strokeRound(g, b, 8, 0xFF2F3237); text(g, l, *f13, cText, b, StringAlignmentCenter, StringAlignmentCenter);
        gHits.push_back({b, (int)i, 0});
      }
      if (!last) g.FillRectangle(&line, X, y + kRowH - 1, CW, 1.f);
      y += kRowH;
    }
    gContentH = y + scroll + 28;
    if (gContentH > Hh) { float bar = Hh * Hh / gContentH, by = scroll / (gContentH - Hh) * (Hh - bar); fillRound(g, RectF(W - 6, by + 2, 3, bar - 4), 1.5f, 0xFF3A3D43); }
    g.Restore(colState);
    }
    if (entering) { layHits.assign(gHits.begin() + hitsBefore, gHits.end()); if (layHits.empty()) layHits.push_back({RectF(), -1, -1}); }
    }
    if (entering) {  // composite the column: it rises 10 px while it fades in
      g.Flush(Gdiplus::FlushIntentionSync);
      const int x0 = (int)std::lround(kNavW * s), dy = (int)std::lround((1 - enter) * 10 * s);
      RECT col{x0, 0, rc.right, rc.bottom}; HBRUSH bg = CreateSolidBrush(RGB((cWindow >> 16) & 255, (cWindow >> 8) & 255, cWindow & 255)); FillRect(mem, &col, bg); DeleteObject(bg);
      BLENDFUNCTION bf{AC_SRC_OVER, 0, (BYTE)std::lround(255 * enter), 0};
      AlphaBlend(mem, x0, dy, rc.right - x0, rc.bottom - dy, layDC, x0, 0, rc.right - x0, rc.bottom - dy, bf);
      for (auto& hh : gHits) if (hh.part != 10) hh.rc.Y += (1 - enter) * 10;
    }
  }
  SelectObject(mem, old);
  if (gDemoOut) { savePng(bmp, gDemoOut); ReleaseDC(nullptr, dc); } else { SelectObject(mem, bmp); BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, old); EndPaint(h, &ps); }
  DeleteObject(bmp); DeleteDC(mem);
}
static void redraw() { InvalidateRect(gMain, nullptr, FALSE); }
static const Hit* hitAt(LPARAM lp) { float s = scaleOf(gMain), x = (short)LOWORD(lp) / s, y = (short)HIWORD(lp) / s;
  for (auto& h : gHits) if (x >= h.rc.X && y >= h.rc.Y && x < h.rc.X + h.rc.Width && y < h.rc.Y + h.rc.Height && (h.part == 10 || x > kNavW)) return &h; return nullptr; }
static int sliderAt(const Row& r, const RectF& rc, LPARAM lp) { float s = scaleOf(gMain), x = (short)LOWORD(lp) / s; float t = std::clamp((x - rc.X - 8) / (rc.Width - 16), 0.f, 1.f);
  int v = r.lo + (int)std::lround(t * (r.hi - r.lo)); int step = r.hi - r.lo > 5000 ? 50 : 10; return std::clamp(r.lo + (v - r.lo + step / 2) / step * step, r.lo, r.hi); }
static void scrollBy(float d) { RECT rc; GetClientRect(gMain, &rc); float maxS = std::max(0.f, gContentH - rc.bottom / scaleOf(gMain)); gScroll = std::clamp(gScroll + d, 0.f, maxS); kick(); redraw(); }

// ---- drop-down list
static int gPopRow = -1, gPopHot = -1; static float gPopScroll = 0; static std::vector<Opt> gPopOpts; static ULONGLONG gPopClosed = 0;
static const float kItemH = 32; static double gPopT0 = 0;
static void closePop() { if (gPop) { HWND p = gPop; gPop = nullptr; DestroyWindow(p); gPopClosed = GetTickCount64(); } }
static LRESULT CALLBACK popProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  const float s = scaleOf(h);
  switch (m) {
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT rc; GetClientRect(h, &rc);
      HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ old = SelectObject(mem, bmp);
      { Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(Color(cSurface)); g.ScaleTransform(s, s); auto f13 = font(13); std::string cur = upper(get(page()[gPopRow].key, "none"));
        for (size_t i = 0; i < gPopOpts.size(); i++) { RectF r(4, 4 + i * kItemH - gPopScroll, rc.right / s - 8, kItemH);
          bool sel = upper(gPopOpts[i].value) == cur; if ((int)i == gPopHot || sel) fillRound(g, r, 6, (int)i == gPopHot ? cRaised : 0xFF1A1C1F);
          if (sel) fillRound(g, RectF(r.X + 2, r.Y + 9, 3, kItemH - 18), 1.5f, cAccent);
          text(g, gPopOpts[i].label, *f13, cText, RectF(r.X + 12, r.Y, r.Width - 16, r.Height), StringAlignmentNear, StringAlignmentCenter); } }
      BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: { int i = (int)(((short)HIWORD(lp) / s - 4 + gPopScroll) / kItemH); if (i < 0 || i >= (int)gPopOpts.size()) i = -1; if (i != gPopHot) { gPopHot = i; InvalidateRect(h, nullptr, FALSE); } return 0; }
    case WM_MOUSEWHEEL: { RECT rc; GetClientRect(h, &rc); float maxS = std::max(0.f, gPopOpts.size() * kItemH + 8 - rc.bottom / s);
      gPopScroll = std::clamp(gPopScroll - GET_WHEEL_DELTA_WPARAM(wp) / 120.f * kItemH * 2, 0.f, maxS); InvalidateRect(h, nullptr, FALSE); return 0; }
    case WM_LBUTTONUP: if (gPopHot >= 0) { std::string k = page()[gPopRow].key, v = gPopOpts[gPopHot].value; closePop(); set(k, v); redraw(); } return 0;
    case kFrameMsg: { frameDone(h); float a = reducedMotion() ? 1 : easeOut((float)(nowMs() - gPopT0) / 140.f); SetLayeredWindowAttributes(h, 0, (BYTE)std::lround(255 * a), LWA_ALPHA); if (a >= 1) frameStop(h); return 0; }
    case WM_KEYDOWN: if (wp == VK_ESCAPE) closePop(); return 0;
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) closePop(); return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}
static void openPop(int row, const RectF& b) {
  if (GetTickCount64() - gPopClosed < 200) return;
  const Row r = page()[row]; gPopOpts = *r.opts; gPopRow = row; gPopHot = -1; gPopScroll = 0;
  std::string cur = get(r.key, "none"); bool known = false; for (auto& o : gPopOpts) known |= upper(o.value) == upper(cur);
  static std::wstring customLabel; static std::string customValue;
  if (!known) { customLabel = labelOf(*r.opts, cur); customValue = cur; gPopOpts.insert(gPopOpts.begin(), Opt{customLabel.c_str(), customValue.c_str()}); }
  const float s = scaleOf(gMain); POINT p{(LONG)std::lround(b.X * s), (LONG)std::lround((b.Y + b.Height + 4) * s)}; ClientToScreen(gMain, &p);
  MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(gMain, MONITOR_DEFAULTTONEAREST), &mi);
  int w = (int)std::lround(b.Width * s), hgt = (int)std::lround(std::min(gPopOpts.size() * kItemH + 8, 320.f) * s);
  if (p.y + hgt > mi.rcWork.bottom) p.y -= hgt + (int)std::lround((b.Height + 8) * s);
  gPopT0 = nowMs(); gPop = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, L"SteamlessSettingsPop", L"", WS_POPUP, p.x, p.y, w, hgt, gMain, nullptr, GetModuleHandleW(nullptr), nullptr);
  SetLayeredWindowAttributes(gPop, 0, reducedMotion() ? 255 : 0, LWA_ALPHA); darkFrame(gPop); ShowWindow(gPop, SW_SHOW); SetForegroundWindow(gPop); frameStart(gPop);
}

// ---- binding editor (buttons): one action or a combination held together (e.g. Ctrl + C, Left trigger + X button)
// The chips at the top are the binding. Click an action to set it; + adds it to the combination; keys can be recorded.
struct BOpt { std::wstring label; std::string value; };
struct BHit { RectF rc; int kind, idx; };  // kind: 0 chip remove, 1 row, 2 row add/remove, 3 tab, 4 clear, 5 record
static HWND gBind; static int gBindRow = -1, gBindTab = 0; static Glide gBindTabG; static float gBindScroll = 0; static ULONGLONG gBindClosed = 0; static double gBindT0 = 0;
static int gBHotKind = -1, gBHotIdx = -1; static std::vector<BHit> gBHits; static bool gRecording = false; static std::vector<UINT> gRecHeld, gRecAll;
static const float kBindW = 360, kBindH = 452, kBItemH = 32;
static const wchar_t* kTabs[] = {L"Gamepad", L"Mouse", L"Keyboard"};
static std::vector<std::string> parts(const std::string& v) {
  std::vector<std::string> out; size_t p = 0;
  while (p <= v.size()) { size_t q = v.find('+', p); std::string t = trim(v.substr(p, q == std::string::npos ? std::string::npos : q - p)); if (!t.empty() && upper(t) != "NONE") out.push_back(t); if (q == std::string::npos) break; p = q + 1; }
  return out;
}
static std::string joinParts(const std::vector<std::string>& ps) { std::string v; for (auto& x : ps) v += (v.empty() ? "" : " + ") + x; return v.empty() ? "none" : v; }
static int findPart(const std::vector<std::string>& ps, const std::string& v) { for (size_t i = 0; i < ps.size(); i++) if (upper(ps[i]) == upper(v)) return (int)i; return -1; }
static const std::vector<BOpt>& tabOpts(int tab) {
  static std::vector<BOpt> t[3]; if (!t[0].empty()) return t[tab];
  for (auto& o : kButtonOpts) { std::string v = o.value; if (v.rfind("pad:", 0) == 0) t[0].push_back({o.label, v}); else if (v.rfind("mouse:", 0) == 0) t[1].push_back({o.label, v}); }
  t[2].push_back({L"Record keys", "@record"});
  auto key = [&](UINT vk) { t[2].push_back({keys::labelOf(vk), "key:" + keys::nameOf(vk)}); };
  for (auto& k : keys::kKeys) key(k.vk);
  for (UINT c = 'A'; c <= 'Z'; c++) key(c); for (UINT c = '0'; c <= '9'; c++) key(c);
  for (UINT f = 0; f < 12; f++) key(VK_F1 + f); for (UINT n = 0; n < 10; n++) key(VK_NUMPAD0 + n);
  return t[tab];
}
static std::string bindKey() { return page()[gBindRow].key; }
static void closeBind() { if (gBind) { HWND p = gBind; gBind = nullptr; gRecording = false; DestroyWindow(p); gBindClosed = GetTickCount64(); } }
static void paintBind(HWND h) {
  PAINTSTRUCT ps{}; RECT rc; GetClientRect(h, &rc); HDC dc = gDemoOut ? GetDC(nullptr) : BeginPaint(h, &ps); const float s = scaleOf(h), W = rc.right / s, H = rc.bottom / s;
  HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ old = SelectObject(mem, bmp);
  {
    Graphics g(mem); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.Clear(Color(cSurface)); g.ScaleTransform(s, s); gBHits.clear();
    auto f12 = font(12), f13 = font(13), f13b = font(13, true); SolidBrush line(cLine);
    const Row row = page()[gBindRow]; auto ps_ = parts(get(row.key, "none"));
    auto hot = [&](int k, int i) { return gBHotKind == k && gBHotIdx == i; };
    // header: which button, and Clear
    text(g, row.label, *f13b, cText, RectF(14, 10, W - 100, 24), StringAlignmentNear, StringAlignmentCenter);
    if (!ps_.empty() && !gRecording) { float cw = measure(g, L"Clear", *f12).Width + 16; RectF c(W - 14 - cw, 10, cw, 24);
      if (hot(4, 0)) fillRound(g, c, 6, cRaised); text(g, L"Clear", *f12, hot(4, 0) ? cText : cMuted, c, StringAlignmentCenter, StringAlignmentCenter); gBHits.push_back({c, 4, 0}); }
    // the binding, as chips joined by +
    std::vector<std::wstring> chips; if (gRecording) for (UINT vk : gRecAll) chips.push_back(keys::labelOf(vk)); else for (auto& p : ps_) chips.push_back(labelOf(kButtonOpts, p));
    float x = 14, y = 42;
    if (chips.empty()) text(g, gRecording ? L"Press keys…" : L"None", *f13, gRecording ? cAccent : cDim, RectF(14, y, W - 28, 28), StringAlignmentNear, StringAlignmentCenter);
    for (size_t i = 0; i < chips.size(); i++) {
      const float tw = measure(g, chips[i], *f13).Width, cw = tw + (gRecording ? 22 : 40);
      if (i) { if (x + 18 + cw > W - 14) { x = 14; y += 34; } else { text(g, L"+", *f13, cMuted, RectF(x, y, 18, 28), StringAlignmentCenter, StringAlignmentCenter); x += 18; } }
      RectF c(x, y, cw, 28); fillRound(g, c, 8, gRecording ? 0xFF1C2A36 : cRaised); if (gRecording) strokeRound(g, c, 8, cAccent);
      text(g, chips[i], *f13, cText, RectF(c.X + 11, c.Y, tw + 4, 28), StringAlignmentNear, StringAlignmentCenter);
      if (!gRecording) { RectF xr(c.X + c.Width - 26, c.Y + 4, 20, 20); if (hot(0, (int)i)) fillRound(g, xr, 5, 0xFF2C2F34);
        Pen xp(Color(hot(0, (int)i) ? cText : cMuted), 1.4f); xp.SetStartCap(LineCapRound); xp.SetEndCap(LineCapRound); const float m = xr.X + 10, n = xr.Y + 10;
        g.DrawLine(&xp, m - 3.5f, n - 3.5f, m + 3.5f, n + 3.5f); g.DrawLine(&xp, m + 3.5f, n - 3.5f, m - 3.5f, n + 3.5f); gBHits.push_back({RectF(xr.X - 2, xr.Y - 2, 24, 24), 0, (int)i}); }
      x += cw;
    }
    y += 28 + 14; g.FillRectangle(&line, 0.f, y, W, 1.f); y += 12;
    // tabs
    RectF tb(14, y, W - 28, 32); fillRound(g, tb, 8, cRaised); const float tw = (tb.Width - 6) / 3;
    gBindTabG.target = (float)gBindTab; if (!gBindTabG.last || gDemoOut) gBindTabG.v = gBindTabG.target;
    fillRound(g, RectF(tb.X + 3 + tw * gBindTabG.v, tb.Y + 3, tw, 26), 6, 0xFF2C2F34);
    for (int i = 0; i < 3; i++) { RectF r(tb.X + 3 + tw * i, tb.Y + 3, tw, 26); float c = std::clamp(1 - std::fabs(gBindTabG.v - i), 0.f, 1.f);
      text(g, kTabs[i], *f13, mix(hot(3, i) ? cBody : cMuted, cText, c), r, StringAlignmentCenter, StringAlignmentCenter); gBHits.push_back({r, 3, i}); }
    y += 32 + 8;
    // the actions of this tab
    const float listTop = y, listBot = H - 36; const auto& opts = tabOpts(gBindTab);
    g.SetClip(RectF(0, listTop, W, listBot - listTop));
    for (size_t i = 0; i < opts.size(); i++) {
      RectF r(6, listTop + i * kBItemH - gBindScroll, W - 12, kBItemH); if (r.Y + r.Height < listTop || r.Y > listBot) continue;
      const bool rec = opts[i].value == "@record", in = !rec && findPart(ps_, opts[i].value) >= 0, rowHot = hot(1, (int)i) || hot(2, (int)i);
      if (rowHot) fillRound(g, r, 6, cRaised); else if (in) fillRound(g, r, 6, 0xFF1A1C1F);
      if (in) fillRound(g, RectF(r.X + 2, r.Y + 9, 3, kBItemH - 18), 1.5f, cAccent);
      if (rec) {
        if (gRecording) { float a = 0.55f + 0.45f * (float)std::sin(nowMs() / 160.0); SolidBrush d(Color((BYTE)(255 * a), (cAccent >> 16) & 255, (cAccent >> 8) & 255, cAccent & 255)); g.FillEllipse(&d, r.X + 13, r.Y + 12, 8.f, 8.f); }
        else { Pen rp(Color(cAccent), 1.4f); g.DrawEllipse(&rp, r.X + 12.5f, r.Y + 11.5f, 9.f, 9.f); SolidBrush d(cAccent); g.FillEllipse(&d, r.X + 15, r.Y + 14, 4.f, 4.f); }
        text(g, gRecording ? L"Press keys now. Esc to cancel." : L"Record keys", *f13, gRecording ? cText : cAccent, RectF(r.X + 30, r.Y, r.Width - 40, r.Height), StringAlignmentNear, StringAlignmentCenter);
        gBHits.push_back({r, 5, (int)i}); continue;
      }
      textFit(g, opts[i].label, *f13, cText, RectF(r.X + 12, r.Y, r.Width - 50, r.Height));
      RectF ib(r.X + r.Width - 30, r.Y + 4, 24, 24);  // add to / remove from the combination
      if (rowHot) { if (hot(2, (int)i)) fillRound(g, ib, 6, 0xFF34373D); else strokeRound(g, ib, 6, 0xFF3A3D43); }
      Pen ip(Color(in && !rowHot ? cAccent : hot(2, (int)i) ? cText : cMuted), 1.6f); ip.SetStartCap(LineCapRound); ip.SetEndCap(LineCapRound); ip.SetLineJoin(LineJoinRound);
      const float m = ib.X + 12, n = ib.Y + 12;
      if (in && !rowHot) { PointF pts[] = {{m - 4.5f, n}, {m - 1.2f, n + 3.3f}, {m + 4.8f, n - 3.6f}}; g.DrawLines(&ip, pts, 3); }
      else if (in) g.DrawLine(&ip, m - 4.f, n, m + 4.f, n);
      else if (rowHot) { g.DrawLine(&ip, m - 4.f, n, m + 4.f, n); g.DrawLine(&ip, m, n - 4.f, m, n + 4.f); }
      gBHits.push_back({ib, 2, (int)i}); gBHits.push_back({r, 1, (int)i});
    }
    g.ResetClip();
    float total = opts.size() * kBItemH; if (total > listBot - listTop) { float bar = (listBot - listTop) * (listBot - listTop) / total, by = listTop + gBindScroll / (total - (listBot - listTop)) * (listBot - listTop - bar); fillRound(g, RectF(W - 5, by + 2, 3, bar - 4), 1.5f, 0xFF3A3D43); }
    // footer
    g.FillRectangle(&line, 0.f, listBot, W, 1.f);
    text(g, L"Click to set  ·  + to combine", *f12, cMuted, RectF(14, listBot, W - 28, H - listBot), StringAlignmentNear, StringAlignmentCenter);
  }
  SelectObject(mem, old);
  if (gDemoOut) { savePng(bmp, gDemoOut); ReleaseDC(nullptr, dc); } else { SelectObject(mem, bmp); BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, old); EndPaint(h, &ps); }
  DeleteObject(bmp); DeleteDC(mem);
}
static void bindScroll(float d) {
  float top = 0; for (auto& x : gBHits) if (x.kind == 3) top = x.rc.Y + x.rc.Height + 3 + 8;  // list top, from the tabs drawn last
  float view = kBindH - 36 - top, maxS = std::max(0.f, tabOpts(gBindTab).size() * kBItemH - view); gBindScroll = std::clamp(gBindScroll + d, 0.f, maxS);
}
static void commitRecording() {
  std::vector<std::string> ps; for (UINT vk : gRecAll) ps.push_back("key:" + keys::nameOf(vk));
  gRecording = false; gRecAll.clear(); gRecHeld.clear(); set(bindKey(), joinParts(ps)); redraw();
}
static LRESULT CALLBACK bindProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  const float s = scaleOf(h);
  switch (m) {
    case WM_PAINT: paintBind(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEMOVE: { float x = (short)LOWORD(lp) / s, y = (short)HIWORD(lp) / s; int k = -1, i = -1;
      for (auto& b : gBHits) if (x >= b.rc.X && y >= b.rc.Y && x < b.rc.X + b.rc.Width && y < b.rc.Y + b.rc.Height) { k = b.kind; i = b.idx; break; }
      if (k != gBHotKind || i != gBHotIdx) { gBHotKind = k; gBHotIdx = i; InvalidateRect(h, nullptr, FALSE); }
      TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0; }
    case WM_MOUSELEAVE: gBHotKind = gBHotIdx = -1; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_SETCURSOR: if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, gBHotKind >= 0 ? (LPCWSTR)IDC_HAND : (LPCWSTR)IDC_ARROW)); return TRUE; } break;
    case WM_MOUSEWHEEL: bindScroll(-GET_WHEEL_DELTA_WPARAM(wp) / 120.f * kBItemH * 2); InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_LBUTTONUP: {
      if (gRecording && gBHotKind != 3) return 0;
      const std::string key = bindKey(); auto ps = parts(get(key, "none")); const int k = gBHotKind, i = gBHotIdx;
      if (k == 0 && i < (int)ps.size()) { ps.erase(ps.begin() + i); set(key, joinParts(ps)); }
      else if (k == 4) set(key, "none");
      else if (k == 3) { gRecording = false; gBindTab = i; gBindScroll = 0; frameStart(h); }
      else if (k == 5) { gRecording = true; gRecAll.clear(); gRecHeld.clear(); frameStart(h); }
      else if (k == 1) { set(key, tabOpts(gBindTab)[i].value); closeBind(); redraw(); return 0; }
      else if (k == 2) { const std::string& v = tabOpts(gBindTab)[i].value; int at = findPart(ps, v); if (at >= 0) ps.erase(ps.begin() + at); else ps.push_back(v); set(key, joinParts(ps)); }
      redraw(); InvalidateRect(h, nullptr, FALSE); return 0; }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
      if (!gRecording) { if (wp == VK_ESCAPE) closeBind(); return 0; }
      if (wp == VK_ESCAPE && gRecAll.empty()) { gRecording = false; InvalidateRect(h, nullptr, FALSE); return 0; }
      if (lp & (1 << 30)) return 0;  // auto-repeat
      UINT vk = keys::normalize((UINT)wp); if (vk == VK_PROCESSKEY || vk == VK_PACKET) return 0;
      if (std::find(gRecHeld.begin(), gRecHeld.end(), vk) == gRecHeld.end()) gRecHeld.push_back(vk);
      if (std::find(gRecAll.begin(), gRecAll.end(), vk) == gRecAll.end()) gRecAll.push_back(vk);
      InvalidateRect(h, nullptr, FALSE); return 0; }
    case WM_KEYUP: case WM_SYSKEYUP: {
      if (!gRecording) return 0;
      UINT vk = keys::normalize((UINT)wp); gRecHeld.erase(std::remove(gRecHeld.begin(), gRecHeld.end(), vk), gRecHeld.end());
      if (gRecHeld.empty() && !gRecAll.empty()) commitRecording();
      InvalidateRect(h, nullptr, FALSE); return 0; }
    case WM_SYSCHAR: case WM_CHAR: return 0;
    case kFrameMsg: { frameDone(h); float a = reducedMotion() ? 1 : easeOut((float)(nowMs() - gBindT0) / 140.f); SetLayeredWindowAttributes(h, 0, (BYTE)std::lround(255 * a), LWA_ALPHA);
      bool busy = gBindTabG.step(55) || a < 1 || gRecording; paintNow(h); if (!busy) frameStop(h); return 0; }
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) closeBind(); return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}
static void openBind(int row, const RectF& b) {
  if (GetTickCount64() - gBindClosed < 200) return;
  gBindRow = row; gBHotKind = gBHotIdx = -1; gBindScroll = 0; gRecording = false; gBindTabG.last = 0;
  auto ps = parts(get(page()[row].key, "none")); gBindTab = 0;  // open on the tab of the first action
  if (!ps.empty()) { std::string f = upper(ps[0]); gBindTab = f.rfind("MOUSE:", 0) == 0 ? 1 : f.rfind("KEY:", 0) == 0 ? 2 : 0; }
  const float s = scaleOf(gMain); int w = (int)std::lround(kBindW * s), hgt = (int)std::lround(kBindH * s);
  POINT p{(LONG)std::lround((b.X + b.Width) * s) - w, (LONG)std::lround((b.Y + b.Height + 4) * s)}; ClientToScreen(gMain, &p);
  MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(gMain, MONITOR_DEFAULTTONEAREST), &mi);
  if (p.y + hgt > mi.rcWork.bottom) p.y -= hgt + (int)std::lround((b.Height + 8) * s);
  p.y = std::max(p.y, mi.rcWork.top + 8); p.x = std::clamp(p.x, mi.rcWork.left + 8, (LONG)mi.rcWork.right - w - 8);
  gBindT0 = nowMs(); gBind = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, L"SteamlessSettingsBind", L"", WS_POPUP, p.x, p.y, w, hgt, gMain, nullptr, GetModuleHandleW(nullptr), nullptr);
  SetLayeredWindowAttributes(gBind, 0, reducedMotion() ? 255 : 0, LWA_ALPHA); darkFrame(gBind); ShowWindow(gBind, SW_SHOW); SetForegroundWindow(gBind); frameStart(gBind);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_PAINT: paintMain(h); return 0;
    case WM_ERASEBKGND: return 1;
    case kFrameMsg: frameDone(h); if (!stepAll()) frameStop(h); paintNow(h); return 0;
    case WM_TIMER:
      { std::wstring st = appStatus(); if (st != gStatus) { gStatus = st; if (gSection == 0) redraw(); } return 0; }
    case WM_ACTIVATE: if (LOWORD(wp) != WA_INACTIVE) { loadFile(); redraw(); } return 0;
    case WM_MOUSEWHEEL: scrollBy(-GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 72); return 0;
    case WM_MOUSEMOVE: {
      if (gDragRow >= 0) { for (auto& x : gHits) if (x.row == gDragRow && x.part == 0) { gDragValue = sliderAt(page()[gDragRow], x.rc, lp); break; } redraw(); return 0; }
      const Hit* x = hitAt(lp); int r = x ? x->row : -1, p = x ? x->part : -1; if (r != gHotRow || p != gHotPart) { gHotRow = r; gHotPart = p; kick(); redraw(); }
      TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0; }
    case WM_MOUSELEAVE: if (gDragRow < 0) { gHotRow = gHotPart = -1; kick(); redraw(); } return 0;
    case WM_SETCURSOR: if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, gHotRow >= 0 ? (LPCWSTR)IDC_HAND : (LPCWSTR)IDC_ARROW)); return TRUE; } break;
    case WM_LBUTTONDOWN: { const Hit* x = hitAt(lp); if (!x) return 0;
      if (x->part == 10) { if (x->row != gSection) enterSection(x->row); gHotRow = -1; redraw(); return 0; }
      const Row r = page()[x->row];
      if (r.kind == W::Slider) { gDragRow = x->row; gDragValue = sliderAt(r, x->rc, lp); SetCapture(h); redraw(); }
      return 0; }
    case WM_LBUTTONUP: {
      if (gDragRow >= 0) { ReleaseCapture(); const Row r = page()[gDragRow]; set(r.key, std::to_string(gDragValue)); gDragRow = -1; redraw(); return 0; }
      const Hit* x = hitAt(lp); if (!x || x->part == 10) return 0; const Row r = page()[x->row];
      if (r.kind == W::Select && r.opts == &kButtonOpts) openBind(x->row, x->rc);
      else if (r.kind == W::Select) openPop(x->row, x->rc);
      else if (r.kind == W::Segment) set(r.key, x->part == 1 ? "pressure" : "switch");
      else if (r.kind == W::Switch) toggle(r);
      else if (r.kind == W::Button) { HWND t = FindWindowW(L"SteamlessControllerTray", nullptr); if (t) PostMessageW(t, WM_COMMAND, 3 /*cmdCheck*/, 0); }
      kick(); redraw(); return 0; }
    case WM_KEYDOWN: if (wp == VK_ESCAPE) DestroyWindow(h); if (wp == VK_DOWN || wp == VK_UP) { enterSection((gSection + (wp == VK_DOWN ? 1 : 4)) % 5); redraw(); } return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)lp; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int show) {
  const bool tool = cmd && !wcsncmp(cmd, L"--", 2);
  HWND other = tool ? nullptr : FindWindowW(L"SteamlessSettings", nullptr); if (other) { ShowWindow(other, SW_RESTORE); SetForegroundWindow(other); return 0; }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); GdiplusSession gdip;
  wchar_t m[MAX_PATH]; GetModuleFileNameW(nullptr, m, MAX_PATH); gBin = m; gBin = gBin.substr(0, gBin.find_last_of(L'\\'));
  if (cmd && *cmd && wcsncmp(cmd, L"--", 2)) { gPath = cmd; if (gPath.size() > 1 && gPath.front() == L'"') gPath = gPath.substr(1, gPath.find(L'"', 1) - 1); }
  else gPath = root() + L"\\config\\layout.ini";
  loadFile(); gStatus = appStatus();
  WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"SteamlessSettings"; wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); RegisterClassW(&wc);
  WNDCLASSW pc{}; pc.lpfnWndProc = popProc; pc.hInstance = inst; pc.lpszClassName = L"SteamlessSettingsPop"; pc.hCursor = wc.hCursor; RegisterClassW(&pc);
  WNDCLASSW bc = pc; bc.lpfnWndProc = bindProc; bc.lpszClassName = L"SteamlessSettingsBind"; RegisterClassW(&bc);
  const DWORD style = WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX;
  UINT dpi = GetDpiForSystem(); RECT r{0, 0, (LONG)(kWinW * dpi / 96), (LONG)(kWinH * dpi / 96)}; AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
  gMain = CreateWindowW(wc.lpszClassName, L"Steamless Controller", style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
  darkFrame(gMain, false); SetTimer(gMain, 1, 1000, nullptr);
  if (cmd && !wcsncmp(cmd, L"--demo ", 7)) {  // --demo <folder>: every section to PNG (uses the installed layout.ini), then exit
    std::wstring dir = cmd + 7; CreateDirectoryW(dir.c_str(), nullptr);
    for (gSection = 0; gSection < 5; gSection++) { std::wstring out = dir + L"\\settings-" + std::to_wstring(gSection) + L".png"; gDemoOut = out.c_str(); paintMain(gMain); }
    gSection = 1; gScroll = 600; { std::wstring out = dir + L"\\settings-1b.png"; gDemoOut = out.c_str(); paintMain(gMain); paintMain(gMain); }
    {  // the binding editor, on a scratch copy of the layout: L4 (a combination), the keyboard tab, and a recording
      gScroll = 0; gSection = 1; std::wstring save = gPath; gPath = dir + L"\\demo-layout.ini"; saveFile();
      auto rows = page(); for (size_t i = 0; i < rows.size(); i++) if (rows[i].key == "L4") gBindRow = (int)i;
      const float s = scaleOf(gMain); HWND bw = CreateWindowExW(WS_EX_TOOLWINDOW, L"SteamlessSettingsBind", L"", WS_POPUP, 0, 0, (int)std::lround(kBindW * s), (int)std::lround(kBindH * s), nullptr, nullptr, inst, nullptr);
      auto shot = [&](const wchar_t* n) { std::wstring out = dir + L"\\" + n + L".png"; gDemoOut = out.c_str(); paintBind(bw); paintBind(bw); };
      gBindTab = 0; gBHotKind = 1; gBHotIdx = 3; shot(L"bind-gamepad");
      set("L4", "key:CTRL + key:SHIFT + key:ESCAPE"); gBindTab = 2; gBHotKind = 2; gBHotIdx = 6; shot(L"bind-keyboard");
      gRecording = true; gRecAll = {VK_CONTROL, 'C'}; gBHotKind = -1; shot(L"bind-recording"); gRecording = false;
      { std::wstring out = dir + L"\\settings-1c.png"; gDemoOut = out.c_str(); gScroll = 700; paintMain(gMain); paintMain(gMain); }
      gPath = save;
    }
    return 0;
  }
  if (cmd && !wcsncmp(cmd, L"--bench ", 8)) {  // --bench <file>: time real frames of a section change, write ms per frame
    ShowWindow(gMain, SW_SHOWNOACTIVATE); UpdateWindow(gMain); std::string res;
    for (int sec : {1, 3, 0}) { enterSection(sec); double t0 = nowMs(), worst = 0; int n = 0;
      while (nowMs() - t0 < 400) { double a = nowMs(); stepAll(); paintNow(gMain); worst = std::max(worst, nowMs() - a); n++; }
      res += "section " + std::to_string(sec) + ": " + std::to_string(400.0 / n) + " ms avg, " + std::to_string(worst) + " ms worst\n";
      t0 = nowMs(); n = 0; worst = 0; while (nowMs() - t0 < 300) { double a = nowMs(); stepAll(); paintNow(gMain); worst = std::max(worst, nowMs() - a); n++; }
      res += "  settled: " + std::to_string(300.0 / n) + " ms avg, " + std::to_string(worst) + " ms worst\n"; }
    FILE* f = _wfopen(cmd + 8, L"w"); if (f) { fputs(res.c_str(), f); fclose(f); } return 0;
  }
  ShowWindow(gMain, show); MSG msg;
  while (GetMessageW(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  return 0;
}
