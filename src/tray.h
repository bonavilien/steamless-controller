// Background build (Steamless Controller.exe, built with -mwindows -DSCB_TRAY): no console window, one instance per
// user, output appended to <install>\steamless.log (rotated at 1 MB), a notification-area icon with a dark menu, and the
// firmware update window. Look and wording: the validated mockups (2026-12-04) and Valve's own Steam strings.
// The installer closes a running copy by sending WM_CLOSE to the "SteamlessControllerTray" window.
// Included at the end of main.cpp; uses gStop and bridgeMain from there.
#pragma once
#ifdef SCB_TRAY
#include <shellapi.h>
#include <shellscalingapi.h>
#include "ui.h"
#include "fwupdate.h"

static HWND gTray, gMenu, gUpd; static UINT gTaskbarCreated; static std::wstring gRoot, gBin; static volatile LONG gConnected = 0;
static const UINT kTrayMsg = WM_APP + 1, kStatusMsg = WM_APP + 2, kNotifyMsg = WM_APP + 3, kEventMsg = WM_APP + 4, kCheckedMsg = WM_APP + 5;
enum Cmd { cmdUpdate = 1, cmdSettings, cmdCheck, cmdLog, cmdQuit };
static const wchar_t* kTrayClass = L"SteamlessControllerTray";

// ---- firmware state, owned by the tray thread (workers post kEventMsg / kCheckedMsg)
static fw::Event gEv{fw::Phase::Nothing};      // last install event
static bool gInstalling = false, gChecking = false;
static std::atomic<bool> gCancel{false};
static bool havePending() { return !fw::gPending.empty(); }
static bool pendingController() { for (auto& u : fw::gPending) if (u.name.find("Triton") != std::string::npos) return true; return false; }
static bool finalPhase(fw::Phase p) { return p == fw::Phase::Complete || p == fw::Phase::Failed || p == fw::Phase::Nothing; }

static void GetDpiForMonitor_(HMONITOR m, UINT* x, UINT* y) { if (FAILED(GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, x, y))) *x = *y = 96; }
static HICON appIcon(int px) { return (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, px, px, 0); }

// ---- notification-area icon
static void trayIcon(DWORD op) {
  NOTIFYICONDATAW nd{}; nd.cbSize = sizeof nd; nd.hWnd = gTray; nd.uID = 1; nd.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP; nd.uCallbackMessage = kTrayMsg;
  const bool on = gConnected;
  ui::TrayState st = gInstalling ? ui::TrayState::Updating : havePending() ? ui::TrayState::UpdateAvailable : on ? ui::TrayState::Connected : ui::TrayState::Waiting;
  nd.hIcon = ui::makeTrayIcon(GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()), st);
  std::wstring tip = std::wstring(ui::kAppName) + L"\n" + (gInstalling ? L"Updating firmware" : on ? L"Controller connected" : L"Waiting for controller");
  wcsncpy(nd.szTip, tip.c_str(), 127);
  SetWindowTextW(gTray, gInstalling ? L"updating" : on ? L"connected" : L"waiting");  // read by the settings window
  Shell_NotifyIconW(op, &nd); if (op == NIM_ADD) { nd.uVersion = NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION, &nd); }
  DestroyIcon(nd.hIcon);
}
static void balloon(const std::wstring& title, const std::wstring& text) {
  NOTIFYICONDATAW nd{}; nd.cbSize = sizeof nd; nd.hWnd = gTray; nd.uID = 1; nd.uFlags = NIF_INFO; nd.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
  nd.hBalloonIcon = appIcon(GetSystemMetrics(SM_CXICON));
  wcsncpy(nd.szInfoTitle, title.c_str(), 63); wcsncpy(nd.szInfo, text.c_str(), 255); Shell_NotifyIconW(NIM_MODIFY, &nd);
  if (nd.hBalloonIcon) DestroyIcon(nd.hBalloonIcon);
}
static void trayStatus(bool connected) { InterlockedExchange(&gConnected, connected); if (gTray) PostMessageW(gTray, kStatusMsg, 0, 0); }

// ---- drawing helpers
static float scaleOf(HWND h) { return GetDpiForWindow(h) / 96.f; }
static const wchar_t* gDemoOut = nullptr;  // --ui-demo: render to this PNG instead of the screen
static void savePng(HBITMAP bmp, const wchar_t* path) {
  UINT n = 0, sz = 0; Gdiplus::GetImageEncodersSize(&n, &sz); std::vector<BYTE> buf(sz); auto* e = (Gdiplus::ImageCodecInfo*)buf.data(); Gdiplus::GetImageEncoders(n, sz, e);
  for (UINT i = 0; i < n; i++) if (!wcscmp(e[i].MimeType, L"image/png")) { Gdiplus::Bitmap b(bmp, nullptr); b.Save(path, &e[i].Clsid, nullptr); }
}
template <class F> static void paintBuffered(HWND h, F draw) {
  PAINTSTRUCT ps{}; RECT rc; GetClientRect(h, &rc); HDC dc = gDemoOut ? GetDC(nullptr) : BeginPaint(h, &ps);
  HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom); HGDIOBJ old = SelectObject(mem, bmp);
  { Gdiplus::Graphics g(mem); g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias); g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit); draw(g, (float)rc.right, (float)rc.bottom); }
  SelectObject(mem, old);
  if (gDemoOut) { savePng(bmp, gDemoOut); ReleaseDC(nullptr, dc); } else { SelectObject(mem, bmp); BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY); SelectObject(mem, old); EndPaint(h, &ps); }
  DeleteObject(bmp); DeleteDC(mem);
}
static void trackLeave(HWND h) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); }
static bool inside(const Gdiplus::RectF& r, float x, float y) { return x >= r.X && y >= r.Y && x < r.X + r.Width && y < r.Y + r.Height; }

// ---- motion clock (the demo freezes it)
static double gDemoNow = -1;
static double animNow() { return gDemoNow >= 0 ? gDemoNow : ui::nowMs(); }
static bool gReduced = false;  // Windows "Animation effects" off: no movement

// ---- the menu (dark popup, mockup "Tray menu"): fades and rises in, rows glide their hover
struct MenuRow { enum Kind { Header, Sep, Item, Update } kind; int cmd; std::wstring label, pill; bool enabled = true, muted = false; float y = 0, h = 0; ui::Glide hover; int badge = 0; };  // badge: 1 spinner, 2 check, 3 warning
static std::wstring gCheckResult; static ULONGLONG gCheckResultUntil = 0; static bool gCheckOk = true;  // shown on the Check row for a few seconds
static std::vector<MenuRow> gRows; static int gHot = -1; static ULONGLONG gMenuClosedAt = 0;
static ui::Glide gMenuOpen; static int gMenuX, gMenuY, gMenuRise;  // final position, and how far it rises (pixels, sign = direction)
static const float kMenuW = 280, kMenuPad = 6;
static void buildMenu() {
  gRows.clear(); gRows.push_back({MenuRow::Header, 0}); gRows.push_back({MenuRow::Sep, 0});
  if (gInstalling) gRows.push_back({MenuRow::Update, cmdUpdate, L"Updating firmware", L"Show"});
  else if (havePending()) gRows.push_back({MenuRow::Update, cmdUpdate, L"Firmware update available", L"Update"});
  gRows.push_back({MenuRow::Item, cmdSettings, L"Settings"});
  { const bool result = !gChecking && GetTickCount64() < gCheckResultUntil;
    MenuRow c{MenuRow::Item, cmdCheck, gChecking ? L"Checking for updates\u2026" : result ? gCheckResult : L"Check for updates", L"", !gChecking && !gInstalling};
    c.badge = gChecking ? 1 : result ? (gCheckOk ? 2 : 3) : 0; gRows.push_back(c); }
  gRows.push_back({MenuRow::Item, cmdLog, L"Open log"});
  gRows.push_back({MenuRow::Sep, 0}); gRows.push_back({MenuRow::Item, cmdQuit, L"Quit", L"", true, true});
  float y = kMenuPad; for (auto& r : gRows) { r.y = y; r.h = r.kind == MenuRow::Header ? 58.f : r.kind == MenuRow::Sep ? 9.f : 40.f; y += r.h + (r.kind == MenuRow::Sep ? 0 : 2); }
}
static float menuHeight() { auto& r = gRows.back(); return r.y + r.h + kMenuPad; }
using Gdiplus::ARGB;
static ARGB mix(ARGB a, ARGB b, float t) {  // a -> b
  auto ch = [&](int sh) { return (ARGB)std::lround(((a >> sh) & 255) + ((((b >> sh) & 255) - (float)((a >> sh) & 255)) * std::clamp(t, 0.f, 1.f))); };
  return ch(24) << 24 | ch(16) << 16 | ch(8) << 8 | ch(0);
}
static void paintMenu(HWND h) {
  const float s = scaleOf(h);
  paintBuffered(h, [&](Gdiplus::Graphics& g, float, float) {
    using namespace ui; using namespace Gdiplus; g.Clear(Color(cSurface)); g.ScaleTransform(s, s);
    auto f13 = font(13), f12 = font(12), f14b = font(14, true), f11b = font(11, true);
    for (size_t i = 0; i < gRows.size(); i++) { auto& r = gRows[i]; RectF rc(kMenuPad, r.y, kMenuW - 2 * kMenuPad, r.h);
      if (r.kind == MenuRow::Header) {
        drawFilled(g, RectF(rc.X + 12, rc.Y + 15, 28, 28), cText);
        text(g, kAppName, *f14b, cText, RectF(rc.X + 52, rc.Y + 10, 220, 20));
        const bool on = gConnected; SolidBrush db(gInstalling || on ? cAccent : cDim); g.FillEllipse(&db, rc.X + 52, rc.Y + 36, 7.f, 7.f);
        text(g, gInstalling ? L"Updating firmware" : on ? L"Controller connected" : L"Waiting for controller", *f12, cMuted, RectF(rc.X + 65, rc.Y + 31, 200, 18));
      } else if (r.kind == MenuRow::Sep) { SolidBrush lb(cBorder); g.FillRectangle(&lb, rc.X + 6, rc.Y + 4, rc.Width - 12, 1.f); }
      else {
        const float hv = r.enabled ? r.hover.v : 0;
        if (r.kind == MenuRow::Update) fillRound(g, rc, 8, mix(cRaised, 0xFF292B30, hv)); else if (hv > 0.01f) fillRound(g, rc, 8, mix(cSurface, cRaised, hv));
        text(g, r.label, *f13, !r.enabled ? cDim : r.muted ? mix(cMuted, cText, hv) : cText, RectF(rc.X + 12, rc.Y, rc.Width - 24, rc.Height), StringAlignmentNear, StringAlignmentCenter);
        if (r.badge) { const float bx = rc.X + rc.Width - 24, byc = rc.Y + rc.Height / 2;
          if (r.badge == 1) { float a = (float)std::fmod(animNow() / 2.2, 360.0); Pen sp(Color(cAccent), 1.8f); sp.SetStartCap(LineCapRound); sp.SetEndCap(LineCapRound); g.DrawArc(&sp, bx - 6, byc - 6, 12.f, 12.f, a, 260); }
          else if (r.badge == 2) { Pen ck(Color(cAccent), 1.9f); ck.SetStartCap(LineCapRound); ck.SetEndCap(LineCapRound); ck.SetLineJoin(LineJoinRound); PointF pts[] = {{bx - 5, byc}, {bx - 1.5f, byc + 3.5f}, {bx + 5.5f, byc - 4}}; g.DrawLines(&ck, pts, 3); }
          else { Pen wk(Color(cWarn), 1.9f); wk.SetStartCap(LineCapRound); wk.SetEndCap(LineCapRound); g.DrawLine(&wk, bx, byc - 5, bx, byc + 1); SolidBrush wd(cWarn); g.FillEllipse(&wd, bx - 1.2f, byc + 3.3f, 2.4f, 2.4f); } }
        if (!r.pill.empty()) { auto sz = measure(g, r.pill, *f11b); float pw = sz.Width + 14, ph = 20; RectF pr(rc.X + rc.Width - 12 - pw, rc.Y + (rc.Height - ph) / 2, pw, ph);
          fillRound(g, pr, ph / 2, mix(cAccent, 0xFF7CC6F9, hv)); text(g, r.pill, *f11b, cOnAccent, pr, StringAlignmentCenter, StringAlignmentCenter); }
      } }
  });
}
static int menuHit(HWND h, LPARAM lp) {
  float s = scaleOf(h), x = (short)LOWORD(lp) / s, y = (short)HIWORD(lp) / s;
  for (size_t i = 0; i < gRows.size(); i++) { auto& r = gRows[i]; if ((r.kind == MenuRow::Item || r.kind == MenuRow::Update) && r.enabled && inside(Gdiplus::RectF(kMenuPad, r.y, kMenuW - 2 * kMenuPad, r.h), x, y)) return (int)i; }
  return -1;
}
static void setHot(HWND h, int i) { gHot = i; for (size_t k = 0; k < gRows.size(); k++) gRows[k].hover.target = (int)k == i ? 1.f : 0.f; ui::frameStart(h); }
static void closeMenu() { if (gMenu) { HWND m = gMenu; gMenu = nullptr; DestroyWindow(m); gMenuClosedAt = GetTickCount64(); } }
static void startCheck(bool manual);
// Rebuilds the rows in place (after a check), resizing the open menu if a row was added
static void refreshMenu() {
  if (!gMenu) return; float oldH = menuHeight(); std::vector<float> hv; for (auto& r : gRows) hv.push_back(r.hover.v);
  int hotCmd = gHot >= 0 ? gRows[gHot].cmd : -1; buildMenu(); gHot = -1;
  for (size_t i = 0; i < gRows.size(); i++) if (gRows[i].cmd == hotCmd && hotCmd > 0) { gHot = (int)i; gRows[i].hover.v = gRows[i].hover.target = 1; }
  if (menuHeight() != oldH) { float s = scaleOf(gMenu); int dh = (int)std::lround((menuHeight() - oldH) * s); RECT r; GetWindowRect(gMenu, &r);
    gMenuY -= gMenuRise > 0 ? dh : 0; SetWindowPos(gMenu, nullptr, r.left, gMenuY, r.right - r.left, r.bottom - r.top + dh, SWP_NOZORDER | SWP_NOACTIVATE); }
  InvalidateRect(gMenu, nullptr, FALSE); ui::frameStart(gMenu);
}
static void menuPick(int i) {
  if (i < 0) return; int cmd = gRows[i].cmd;
  if (cmd == cmdCheck) { startCheck(true); refreshMenu(); return; }  // stays open: the row shows the progress and the result
  closeMenu(); PostMessageW(gTray, WM_COMMAND, cmd, 0);
}
static LRESULT CALLBACK menuProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_PAINT: paintMenu(h); return 0;
    case WM_ERASEBKGND: return 1;
    case ui::kFrameMsg: { ui::frameDone(h);
      bool busy = gMenuOpen.step(45) || gChecking; for (auto& r : gRows) busy |= r.hover.step(40);
      if (gCheckResultUntil && GetTickCount64() >= gCheckResultUntil) { gCheckResultUntil = 0; refreshMenu(); }
      busy |= gCheckResultUntil != 0;
      float t = ui::easeOut(gMenuOpen.v); SetLayeredWindowAttributes(h, 0, (BYTE)std::lround(255 * std::min(1.f, gMenuOpen.v * 1.6f)), LWA_ALPHA);
      SetWindowPos(h, nullptr, gMenuX, gMenuY + (int)std::lround((1 - t) * gMenuRise), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
      ui::paintNow(h); if (!busy) ui::frameStop(h); return 0; }
    case WM_MOUSEMOVE: { int i = menuHit(h, lp); if (i != gHot) setHot(h, i); trackLeave(h); return 0; }
    case WM_MOUSELEAVE: if (gHot != -1) setHot(h, -1); return 0;
    case WM_SETCURSOR: if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW)); return TRUE; } break;
    case WM_LBUTTONUP: menuPick(menuHit(h, lp)); return 0;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE) closeMenu();
      else if (wp == VK_RETURN || wp == VK_SPACE) menuPick(gHot);
      else if (wp == VK_DOWN || wp == VK_UP) { int n = (int)gRows.size(), i = gHot; for (int k = 0; k < n; k++) { i = (i + (wp == VK_DOWN ? 1 : n - 1) + (i < 0 && wp == VK_UP ? 1 : 0)) % n;
          if ((gRows[i].kind == MenuRow::Item || gRows[i].kind == MenuRow::Update) && gRows[i].enabled) break; } setHot(h, i); }
      return 0;
    case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) closeMenu(); return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}
static void openMenu() {
  if (gMenu) { closeMenu(); return; }
  if (GetTickCount64() - gMenuClosedAt < 250) return;  // the click that closed it by taking focus
  buildMenu(); gHot = -1; gReduced = ui::reducedMotion();
  POINT pt; GetCursorPos(&pt); HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST); MONITORINFO mi{sizeof mi}; GetMonitorInfoW(mon, &mi);
  UINT dx, dy; GetDpiForMonitor_(mon, &dx, &dy); const float s = dx / 96.f;
  int w = (int)std::lround(kMenuW * s), hgt = (int)std::lround(menuHeight() * s), gap = (int)(8 * s);
  RECT wa = mi.rcWork; int x = pt.x - w / 2, y = pt.y - hgt - gap; gMenuRise = (int)(10 * s);
  if (pt.y > wa.bottom) y = wa.bottom - hgt - gap; if (pt.y < wa.top) { y = wa.top + gap; gMenuRise = -gMenuRise; }  // taskbar at the bottom / top
  if (pt.x > wa.right) x = wa.right - w - gap; if (pt.x < wa.left) x = wa.left + gap;   // right / left
  gMenuX = std::clamp(x, (int)wa.left + gap, (int)wa.right - w - gap); gMenuY = std::clamp(y, (int)wa.top + gap, (int)wa.bottom - hgt - gap);
  gMenuOpen = ui::Glide{}; gMenuOpen.target = 1; if (gReduced) gMenuOpen.v = 1;
  gMenu = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, L"SteamlessControllerMenu", ui::kAppName, WS_POPUP, gMenuX, gMenuY + (gReduced ? 0 : gMenuRise), w, hgt, gTray, nullptr, GetModuleHandleW(nullptr), nullptr);
  SetLayeredWindowAttributes(gMenu, 0, gReduced ? 255 : 0, LWA_ALPHA);
  ui::darkFrame(gMenu); SetForegroundWindow(gTray); ShowWindow(gMenu, SW_SHOWNOACTIVATE); SetForegroundWindow(gMenu); SetFocus(gMenu); ui::frameStart(gMenu);
}

// ---- the update window (mockups "Update: plug in", "in progress", "complete"; text from steamui HardwareUpdater strings)
// Each step slides and fades in; the plug-in step loops a cable going into the controller's USB-C port; while flashing,
// pulses run along the cable; the result draws its ring and mark.
static Gdiplus::RectF gBtnClose, gBtnA, gBtnB; static int gUpdHot = 0;  // gUpdHot: 1 close, 2 A, 3 B
static ui::Glide gBtnHover[4], gPct; static int gShownGroup = -1; static double gGroupT0 = 0;
static const float kUpdW = 440, kUpdH = 440, kHead = 44, kFoot = 64, kArtTop = kHead + 16, kArtH = 122;
static std::wstring hexTs(const std::string& v) { if (v.empty()) return L""; unsigned long long n = strtoull(v.c_str(), nullptr, 0); wchar_t b[24]; swprintf(b, 24, L"0x%08llX", n); return b; }
static int groupOf(fw::Phase p) { using fw::Phase; return p == Phase::Plug ? 0 : p == Phase::Puck ? 1 : p == Phase::Prep ? 2 : p == Phase::Controller ? 3 : 4; }

// controller (front) with its cable coming down into the top port. plugIn 0 = plug above, 1 = in. pulses: travelling light along the cable.
static void drawCabledController(Gdiplus::Graphics& g, float plugIn, float glow, bool pulses, double t, bool cable = true) {
  using namespace ui; using namespace Gdiplus; const float sc = 1.25f, cx = kUpdW / 2, bx = cx - 48 * sc, by = kArtTop + 14, portY = by + 21.4f * sc;
  drawControllerArt(g, bx, by, sc, cText, cWindow, cAccent, 1.7f, glow);
  if (!cable) return;
  const float tipY = portY + 1 - (1 - plugIn) * 15, plugTop = tipY - 21;
  GraphicsPath c; c.AddBezier(PointF(kUpdW + 4, kArtTop + 12), PointF(kUpdW - 110, kArtTop + 12), PointF(cx, plugTop - 22), PointF(cx, plugTop));
  Pen cp(Color(cText), 1.7f); cp.SetStartCap(LineCapRound); cp.SetEndCap(LineCapRound); g.DrawPath(&cp, &c);
  if (pulses) for (int k = 0; k < 3; k++) { float u = (float)std::fmod(t / 1400.0 + k / 3.0, 1.0); PointF p = pointAlong(c, u);
      SolidBrush pb(Color((BYTE)(255 * std::sin(u * 3.14159f)), (cAccent >> 16) & 255, (cAccent >> 8) & 255, cAccent & 255)); g.FillEllipse(&pb, p.X - 2.6f, p.Y - 2.6f, 5.2f, 5.2f); }
  drawPlugDown(g, cx, tipY, cText, cWindow, 1.7f);
}
// the Puck with its cable to the PC coming from the left, pulses running into it
static void drawCabledPuck(Gdiplus::Graphics& g, bool pulses, double t) {
  using namespace ui; using namespace Gdiplus; const float px = kUpdW / 2 - 18, py = kArtTop + 40;
  GraphicsPath c; c.AddBezier(PointF(-4, kArtTop + 28), PointF(70, kArtTop + 28), PointF(px - 90, py + 15), PointF(px - 21, py + 15));
  Pen cp(Color(cText), 1.7f); cp.SetStartCap(LineCapRound); g.DrawPath(&cp, &c);
  if (pulses) for (int k = 0; k < 3; k++) { float u = (float)std::fmod(t / 1400.0 + k / 3.0, 1.0); PointF p = pointAlong(c, u);
      SolidBrush pb(Color((BYTE)(255 * std::sin(u * 3.14159f)), (cAccent >> 16) & 255, (cAccent >> 8) & 255, cAccent & 255)); g.FillEllipse(&pb, p.X - 2.6f, p.Y - 2.6f, 5.2f, 5.2f); }
  drawPlugLeft(g, px - 21, py + 15, cText, cWindow, 1.7f);
  drawPuckArt(g, px, py, cText, cWindow, cAccent, 1.7f, pulses ? 0.5f + 0.5f * (float)std::sin(t / 220.0) : 1.f);
}
static void button(Gdiplus::Graphics& g, Gdiplus::RectF& slot, float right, float y, const std::wstring& label, bool primary, float hv) {
  using namespace ui; auto f = font(13, primary); float w = std::max(80.f, measure(g, label, *f).Width + 34); slot = Gdiplus::RectF(right - w, y, w, 36);
  if (primary) fillRound(g, slot, 8, mix(cAccent, 0xFF7CC6F9, hv)); else { if (hv > 0.01f) fillRound(g, slot, 8, mix(cWindow, cRaised, hv)); strokeRound(g, slot, 8, 0xFF2F3237); }
  text(g, label, *f, primary ? cOnAccent : cText, slot, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
}
// draws the step's content and footer (everything but the header) with the window's background, at time t
static void drawStep(Gdiplus::Graphics& g, double t, float since) {
  using namespace ui; using namespace Gdiplus; using fw::Phase;
  auto f12 = font(12), f13 = font(13), f14 = font(14), f20 = font(20, true, true);
  const float L = 28, bw = kUpdW - 2 * L, fy = kUpdH - kFoot, by = fy + (kFoot - 36) / 2, textTop = kArtTop + kArtH + 8; gBtnA = gBtnB = RectF();
  auto stack = [&](std::vector<std::pair<std::wstring, std::pair<const Font*, ARGB>>> parts, float top, float gap) {
    float y = top; for (auto& p : parts) { std::wstring w = wrap(g, p.first, *p.second.first, bw); auto sz = measure(g, w, *p.second.first, bw + 40);
      text(g, w, *p.second.first, p.second.second, RectF(L, y, bw + 40, sz.Height + 2)); y += sz.Height + gap; } return y; };
  const Phase ph = gEv.phase;
  if (ph == Phase::Plug) {
    float u = gReduced ? 0.6f : (float)std::fmod(t / 2600.0, 1.0);  // loop: plug goes in, port lights, plug lifts
    float in = u < 0.42f ? easeInOut(u / 0.42f) : u < 0.82f ? 1.f : 1 - easeInOut((u - 0.82f) / 0.18f);
    float glow = u < 0.42f ? 0 : u < 0.82f ? (float)std::sin((u - 0.42f) / 0.40f * 3.14159f) : 0;
    drawCabledController(g, in, glow, false, t);
    stack({{L"Update Steam Controller", {f20.get(), cText}},
           {L"Plug your Steam Controller directly into your PC with a USB-C cable, using the USB-C port on the front of the controller.", {f14.get(), cBody}},
           {L"You can unplug your Steam Controller Puck and use that USB-C cable to connect your controller.", {f13.get(), cMuted}}}, textTop, 10);
    float a = gReduced ? 1 : 0.45f + 0.55f * (0.5f + 0.5f * (float)std::sin(t / 260.0));
    SolidBrush wd(Color((BYTE)(255 * a), (cWarn >> 16) & 255, (cWarn >> 8) & 255, cWarn & 255)); g.FillEllipse(&wd, 20.f, fy + kFoot / 2 - 3.5f, 7.f, 7.f);
    text(g, L"Waiting for controller", *f12, cMuted, RectF(34, fy, 220, kFoot), StringAlignmentNear, StringAlignmentCenter);
    button(g, gBtnA, kUpdW - 20, by, L"Cancel", false, gBtnHover[2].v);
  } else if (ph == Phase::Puck || ph == Phase::Prep || ph == Phase::Controller) {
    const bool puck = ph == Phase::Puck;
    if (puck) drawCabledPuck(g, !gReduced, t); else drawCabledController(g, 1, ph == Phase::Controller ? 1.f : 0.f, ph == Phase::Controller && !gReduced, t, ph == Phase::Controller);
    std::wstring title = puck ? L"Steam Controller Puck" : L"Updating Steam Controller";
    std::wstring body = puck ? L"Updating Steam Controller Puck firmware, do not unplug" : L"Updating Steam Controller firmware, do not unplug";
    float y = stack({{title, {f20.get(), cText}}, {body, {f14.get(), cBody}}}, textTop, 10) + 10;
    RectF track(L, y, bw, 6); fillRound(g, track, 3, cLine);
    if (gEv.pct >= 0) { float p = gPct.v; if (p > 0.2f) fillRound(g, RectF(L, y, std::max(6.f, bw * std::min(p, 100.f) / 100.f), 6), 3, cAccent); }
    else { float seg = bw * 0.28f, u = (float)std::fmod(t / 1300.0, 1.0), x0 = L - seg + (bw + seg) * easeInOut(u); g.SetClip(track); fillRound(g, RectF(x0, y, seg, 6), 3, cAccent); g.ResetClip(); }
    y += 14; text(g, ph == Phase::Prep ? L"Preparing" : gEv.pct > 0 ? L"Programming" : L"Starting", *f12, cMuted, RectF(L, y, bw, 18));
    if (gEv.pct >= 0) text(g, std::to_wstring((int)std::lround(gPct.v)) + L"%", *f12, cMuted, RectF(L, y, bw, 18), StringAlignmentFar);
    if (!gEv.from.empty()) text(g, hexTs(gEv.from) + L"  \u2192  " + hexTs(gEv.to), *f12, cMuted, RectF(20, fy, 300, kFoot), StringAlignmentNear, StringAlignmentCenter);
    text(g, puck ? L"Puck" : L"Controller", *f12, cMuted, RectF(kUpdW - 220, fy, 200, kFoot), StringAlignmentFar, StringAlignmentCenter);
  } else {  // Complete / Nothing / Failed: the ring draws itself, then the mark
    const bool bad = ph == Phase::Failed; ARGB c = bad ? cWarn : cAccent;
    std::wstring title = bad ? L"Update failed" : L"Updates complete";
    std::wstring body = bad ? L"Something went wrong, power cycle your controllers and try again"
                      : ph == Phase::Nothing ? L"Your Steam Controller is up to date."
                      : gEv.controller ? L"Your Steam Controller updates are now complete. If you unplugged your Puck to update your Controller, make sure to plug it back in."
                                       : L"Your Steam Controller Puck updates are now complete.";
    const float rx = kUpdW / 2 - 32, ry = kArtTop + 22; float ringT = gReduced ? 1 : easeOut((since - 80) / 520.f), markT = gReduced ? 1 : easeOut((since - 420) / 320.f);
    Pen ring(Color(c), 2.4f); ring.SetStartCap(LineCapRound); ring.SetEndCap(LineCapRound); if (ringT > 0) g.DrawArc(&ring, rx, ry, 64.f, 64.f, -90, 360 * ringT);
    SolidBrush halo(Color((BYTE)(28 * ringT), (c >> 16) & 255, (c >> 8) & 255, c & 255)); g.FillEllipse(&halo, rx, ry, 64.f, 64.f);
    Pen mark(Color(c), 3.f); mark.SetStartCap(LineCapRound); mark.SetEndCap(LineCapRound); mark.SetLineJoin(LineJoinRound);
    const float mx = rx + 32, my = ry + 32;
    if (markT > 0) {
      if (bad) { g.DrawLine(&mark, mx, my - 13, mx, my - 13 + 16 * markT); if (markT > 0.9f) { SolidBrush d(c); g.FillEllipse(&d, mx - 2, my + 9, 4.f, 4.f); } }
      else { PointF a(mx - 12, my + 1), b(mx - 4, my + 9), e(mx + 13, my - 9); float l1 = 11.3f, l2 = 24.7f, d = (l1 + l2) * markT;
        if (d <= l1) g.DrawLine(&mark, a, PointF(a.X + (b.X - a.X) * d / l1, a.Y + (b.Y - a.Y) * d / l1));
        else { PointF pts[] = {a, b, PointF(b.X + (e.X - b.X) * (d - l1) / l2, b.Y + (e.Y - b.Y) * (d - l1) / l2)}; g.DrawLines(&mark, pts, 3); } }
    }
    stack({{title, {f20.get(), cText}}, {body, {f14.get(), cBody}}}, textTop - 8, 10);
    button(g, gBtnA, kUpdW - 20, by, L"Done", true, gBtnHover[2].v);
    if (bad) button(g, gBtnB, gBtnA.X - 8, by, L"Open log", false, gBtnHover[3].v);
  }
}
static void paintUpd(HWND h) {
  const float s = scaleOf(h); const double t = animNow();
  int grp = groupOf(gEv.phase); if (grp != gShownGroup) { gShownGroup = grp; gGroupT0 = t; }
  const float since = (float)(t - gGroupT0), enter = gReduced ? 1 : ui::easeOut(since / 320.f);
  paintBuffered(h, [&](Gdiplus::Graphics& g, float W, float H) {
    using namespace ui; using namespace Gdiplus; g.Clear(Color(cWindow));
    // the step, rendered on the window background, then faded and slid in (keeps ClearType)
    // settled: drawn straight into the frame; entering: drawn on a GDI layer and blended (AlphaBlend is fast, a GDI+
    // ColorMatrix over the whole window cost ~25 ms a frame)
    if (enter >= 1) { GraphicsState st = g.Save(); g.ScaleTransform(s, s); g.SetClip(RectF(0, kHead + 1, kUpdW, kUpdH)); drawStep(g, t, since); g.Restore(st); }
    else {
      static HDC lDC = nullptr; static HBITMAP lBmp = nullptr; static int lw = 0, lh = 0;
      HDC target = g.GetHDC();
      if (!lDC) lDC = CreateCompatibleDC(target);
      if (lw != (int)W || lh != (int)H) { if (lBmp) DeleteObject(lBmp); lBmp = CreateCompatibleBitmap(target, (int)W, (int)H); SelectObject(lDC, lBmp); lw = (int)W; lh = (int)H; }
      { Graphics lg(lDC); lg.SetSmoothingMode(SmoothingModeAntiAlias); lg.SetPixelOffsetMode(PixelOffsetModeHalf); lg.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        lg.Clear(Color(cWindow)); lg.ScaleTransform(s, s); lg.SetClip(RectF(0, kHead + 1, kUpdW, kUpdH)); drawStep(lg, t, since); }
      const int headPx = (int)std::lround((kHead + 1) * s), fyPx = (int)std::lround((kUpdH - kFoot) * s), rise = (int)std::lround((1 - enter) * 12 * s);
      BLENDFUNCTION bf{AC_SRC_OVER, 0, (BYTE)std::lround(255 * enter), 0};
      AlphaBlend(target, 0, headPx + rise, (int)W, fyPx - headPx - rise, lDC, 0, headPx, (int)W, fyPx - headPx - rise, bf);  // the step rises
      AlphaBlend(target, 0, fyPx, (int)W, (int)H - fyPx, lDC, 0, fyPx, (int)W, (int)H - fyPx, bf);                           // the buttons only fade
      g.ReleaseHDC(target);
    }
    // header and lines (static)
    g.ScaleTransform(s, s); auto f12 = font(12); SolidBrush line(cLine);
    drawFilled(g, RectF(16, 13, 18, 18), cMuted); text(g, kAppName, *f12, cMuted, RectF(44, 0, 300, kHead), StringAlignmentNear, StringAlignmentCenter);
    gBtnClose = RectF(kUpdW - 44, 4, 36, 36); if (gBtnHover[1].v > 0.01f) fillRound(g, gBtnClose, 8, mix(cWindow, cRaised, gBtnHover[1].v));
    { Pen x(Color(mix(cMuted, cText, gBtnHover[1].v)), 1.5f); x.SetStartCap(LineCapRound); x.SetEndCap(LineCapRound); float cx = gBtnClose.X + 18, cy = gBtnClose.Y + 18;
      g.DrawLine(&x, cx - 5, cy - 5, cx + 5, cy + 5); g.DrawLine(&x, cx + 5, cy - 5, cx - 5, cy + 5); }
    g.FillRectangle(&line, 0.f, kHead, kUpdW, 1.f); g.FillRectangle(&line, 0.f, kUpdH - kFoot, kUpdW, 1.f);
  });
}
static bool updAnimating() {  // anything moving in the update window right now
  using fw::Phase; const Phase p = gEv.phase; float since = (float)(animNow() - gGroupT0);
  if (gReduced) return false;
  return p == Phase::Plug || p == Phase::Puck || p == Phase::Controller || p == Phase::Prep || since < 900;
}
static void openLog() { ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + gRoot + L"\\steamless.log\"").c_str(), nullptr, SW_SHOWNORMAL); }
static void closeUpd() {
  if (!gUpd) return;
  if (gEv.phase == fw::Phase::Plug) { gCancel = true; ShowWindow(gUpd, SW_HIDE); return; }
  if (gInstalling) { ShowWindow(gUpd, SW_HIDE); return; }  // keeps running; the menu's "Show" brings it back
  HWND u = gUpd; gUpd = nullptr; DestroyWindow(u);
}
static LRESULT CALLBACK updProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_NCCALCSIZE: if (wp) return 0; break;  // the whole window is client area; DWM keeps the frame, shadow and corners
    case WM_NCHITTEST: { LRESULT r = DefWindowProcW(h, m, wp, lp); if (r != HTCLIENT) return r; POINT p{(short)LOWORD(lp), (short)HIWORD(lp)}; ScreenToClient(h, &p);
      float s = scaleOf(h), x = p.x / s, y = p.y / s; return y < kHead && !inside(gBtnClose, x, y) ? HTCAPTION : HTCLIENT; }
    case WM_PAINT: paintUpd(h); return 0;
    case WM_ERASEBKGND: return 1;
    case ui::kFrameMsg: { ui::frameDone(h);
      bool busy = false; for (int i = 1; i < 4; i++) busy |= gBtnHover[i].step(50);
      gPct.target = (float)std::max(0, gEv.pct); busy |= gPct.step(220);
      if (busy || updAnimating()) ui::paintNow(h); return 0; }
    case WM_MOUSEMOVE: { float s = scaleOf(h), x = (short)LOWORD(lp) / s, y = (short)HIWORD(lp) / s;
      int hot = inside(gBtnClose, x, y) ? 1 : inside(gBtnA, x, y) ? 2 : inside(gBtnB, x, y) ? 3 : 0; gUpdHot = hot;
      for (int i = 1; i < 4; i++) gBtnHover[i].target = i == hot ? 1.f : 0.f; trackLeave(h); return 0; }
    case WM_MOUSELEAVE: gUpdHot = 0; for (auto& b : gBtnHover) b.target = 0; return 0;
    case WM_SETCURSOR: if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, gUpdHot ? (LPCWSTR)IDC_HAND : (LPCWSTR)IDC_ARROW)); return TRUE; } break;
    case WM_LBUTTONUP: { int hot = gUpdHot; if (hot == 1 || hot == 2) closeUpd(); if (hot == 3) openLog(); return 0; }
    case WM_KEYDOWN: if (wp == VK_ESCAPE || (wp == VK_RETURN && finalPhase(gEv.phase))) closeUpd(); return 0;
    case WM_CLOSE: closeUpd(); return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)lp; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
  }
  return DefWindowProcW(h, m, wp, lp);
}
static void showUpd() {
  gReduced = ui::reducedMotion();
  if (!gUpd) {
    POINT pt; GetCursorPos(&pt); HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY); MONITORINFO mi{sizeof mi}; GetMonitorInfoW(mon, &mi);
    UINT dx, dy; GetDpiForMonitor_(mon, &dx, &dy); const float s = dx / 96.f; int w = (int)std::lround(kUpdW * s), hgt = (int)std::lround(kUpdH * s);
    RECT wa = mi.rcWork; int x = wa.left + (wa.right - wa.left - w) / 2, y = wa.top + (wa.bottom - wa.top - hgt) / 2;
    gShownGroup = -1;
    gUpd = CreateWindowExW(WS_EX_APPWINDOW, L"SteamlessControllerUpdate", L"Update Steam Controller", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, x, y, w, hgt, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ui::darkFrame(gUpd); MARGINS mg{0, 0, 1, 0}; DwmExtendFrameIntoClientArea(gUpd, &mg); SetWindowPos(gUpd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    ui::frameStart(gUpd);
  }
  ShowWindow(gUpd, IsIconic(gUpd) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(gUpd); InvalidateRect(gUpd, nullptr, FALSE);
}

// ---- firmware actions
static void startCheck(bool manual) {
  if (fw::gBusy || gChecking) return; gChecking = true;
  std::thread([manual] { fw::refreshAndCheck([manual](const std::vector<fw::Unit>&) { PostMessageW(gTray, kCheckedMsg, manual, fw::exists(fw::exe())); }); }).detach();
}
static void startInstall() {
  if (gInstalling) { showUpd(); return; }
  if (fw::gBusy || fw::gPending.empty()) return;
  gInstalling = true; gCancel = false; gEv = fw::Event{fw::Phase::Prep}; showUpd(); trayIcon(NIM_MODIFY);
  std::thread([] { fw::install([](const fw::Event& e) { PostMessageW(gTray, kEventMsg, 0, (LPARAM)new fw::Event(e)); }, gCancel); }).detach();
}
static void onEvent(const fw::Event& e) {
  gEv = e; using fw::Phase;
  if (e.phase == Phase::Cancelled || finalPhase(e.phase)) { gInstalling = false; trayIcon(NIM_MODIFY); }
  if (e.phase == Phase::Cancelled) { if (gUpd) { HWND u = gUpd; gUpd = nullptr; DestroyWindow(u); } return; }
  if (e.phase == Phase::Plug || finalPhase(e.phase)) showUpd();  // needs the person: bring the window back
  else if (gUpd) InvalidateRect(gUpd, nullptr, FALSE);
}

static LRESULT CALLBACK trayProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (gTaskbarCreated && m == gTaskbarCreated) { trayIcon(NIM_ADD); return 0; }  // Explorer restarted
  switch (m) {
    case kStatusMsg: trayIcon(NIM_MODIFY); if (gMenu) InvalidateRect(gMenu, nullptr, FALSE); return 0;
    case kEventMsg: { auto* e = (fw::Event*)lp; onEvent(*e); delete e; return 0; }
    case WM_APP + 6: startCheck(false); return 0;  // daily check
    case kCheckedMsg: gChecking = false; trayIcon(NIM_MODIFY);
      if (wp) { gCheckOk = lp != 0; gCheckResult = havePending() ? L"Update available" : gCheckOk ? L"Up to date" : L"Could not check for updates"; gCheckResultUntil = GetTickCount64() + 5000; }
      if (gMenu) { refreshMenu(); return 0; }  // the open menu shows it
      if (havePending()) balloon(L"Firmware Update", pendingController() ? L"A firmware update is available for your Steam Controller" : L"A firmware update is available for your Steam Controller Puck");
      else if (wp) balloon(L"Firmware Update", lp ? L"Your Steam Controller is up to date." : L"Could not check for updates. Open Steam once, or check your connection.");
      return 0;
    case kTrayMsg:
      switch (LOWORD(lp)) {
        case NIN_BALLOONUSERCLICK: if (havePending() || gInstalling) startInstall(); return 0;
        // version 4 icons send WM_LBUTTONUP and then NIN_SELECT for one left click: answering both opened and closed the menu
        case WM_CONTEXTMENU: case NIN_SELECT: case NIN_KEYSELECT: openMenu(); return 0;
      }
      return 0;
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case cmdUpdate: startInstall(); break;
        case cmdSettings: ShellExecuteW(nullptr, L"open", (gBin + L"\\Steamless Controller Settings.exe").c_str(), nullptr, gBin.c_str(), SW_SHOWNORMAL); break;
        case cmdCheck: startCheck(true); break;
        case cmdLog: openLog(); break;
        case cmdQuit: if (gInstalling) { showUpd(); break; } std::printf("quit from the tray menu\n"); std::fflush(stdout); SetEvent(gStop); break;
      }
      return 0;
    case WM_CLOSE: std::printf("close requested (setup or uninstall)\n"); std::fflush(stdout); SetEvent(gStop); return 0;
    case WM_ENDSESSION: if (wp) { std::printf("Windows is signing out or shutting down\n"); std::fflush(stdout); SetEvent(gStop); Sleep(300); } return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}

static void registerUi(HINSTANCE inst) {
    WNDCLASSW wc{}; wc.lpfnWndProc = trayProc; wc.hInstance = inst; wc.lpszClassName = kTrayClass; RegisterClassW(&wc);
    WNDCLASSW mc{}; mc.lpfnWndProc = menuProc; mc.hInstance = inst; mc.lpszClassName = L"SteamlessControllerMenu"; mc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); RegisterClassW(&mc);
    WNDCLASSW uc{}; uc.lpfnWndProc = updProc; uc.hInstance = inst; uc.lpszClassName = L"SteamlessControllerUpdate"; uc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); uc.hIcon = appIcon(32); RegisterClassW(&uc);
}
// --ui-demo <folder>: renders the menu and every update-window state to PNG files (for checking the look), then exits.
static int uiDemo(const std::wstring& dir) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); ui::GdiplusSession gdip; HINSTANCE inst = GetModuleHandleW(nullptr); registerUi(inst);
  CreateDirectoryW(dir.c_str(), nullptr); gTray = CreateWindowW(kTrayClass, ui::kAppName, 0, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
  gConnected = 1; fw::gPending = {fw::Unit{"Triton ESB", "FX0", "0x6A628345", "0x6AE90BC5"}}; std::wstring out;
  buildMenu(); float s = GetDpiForSystem() / 96.f;
  HWND mw = CreateWindowExW(WS_EX_TOOLWINDOW, L"SteamlessControllerMenu", L"", WS_POPUP, 0, 0, (int)std::lround(kMenuW * s), (int)std::lround(menuHeight() * s), nullptr, nullptr, inst, nullptr);
  gHot = 4; gRows[4].hover.v = 1; out = dir + L"\\menu.png"; gDemoOut = out.c_str(); paintMenu(mw); gDemoOut = nullptr;
  { auto pending = fw::gPending; fw::gPending.clear(); gHot = -1; gDemoNow = 400;
    gChecking = true; buildMenu(); out = dir + L"\\menu-checking.png"; gDemoOut = out.c_str(); paintMenu(mw);
    gChecking = false; gCheckOk = true; gCheckResult = L"Up to date"; gCheckResultUntil = GetTickCount64() + 60000; buildMenu(); out = dir + L"\\menu-uptodate.png"; gDemoOut = out.c_str(); paintMenu(mw);
    gCheckOk = false; gCheckResult = L"Could not check for updates"; buildMenu(); out = dir + L"\\menu-failed.png"; gDemoOut = out.c_str(); paintMenu(mw);
    gDemoOut = nullptr; gCheckResultUntil = 0; gDemoNow = -1; fw::gPending = pending; buildMenu(); }
  using fw::Phase; struct { const wchar_t* name; fw::Event e; } st[] = {
    {L"plug", {Phase::Plug, -1, "0x6A628345", "0x6AE90BC5"}}, {L"puck", {Phase::Puck, 40, "0x6AC6869B", "0x6AD00000"}},
    {L"prep", {Phase::Prep, -1, "0x6A628345", "0x6AE90BC5"}}, {L"controller", {Phase::Controller, 62, "0x6A628345", "0x6AE90BC5"}},
    {L"complete", {Phase::Complete, -1, "", "", true}}, {L"complete-puck", {Phase::Complete}}, {L"failed", {Phase::Failed}}};
  HWND uw = CreateWindowExW(0, L"SteamlessControllerUpdate", L"", WS_POPUP, 0, 0, (int)std::lround(kUpdW * s), (int)std::lround(kUpdH * s), nullptr, nullptr, inst, nullptr);
  // each state settled (10 s after it appeared, at a chosen point of its loops), plus frames in the middle of a motion
  auto frame = [&](const fw::Event& e, double since, double loop, const std::wstring& name) {
    gEv = e; gShownGroup = groupOf(e.phase); gGroupT0 = 100000; gDemoNow = 100000 + since + loop; gPct.v = (float)std::max(0, e.pct);
    out = dir + L"\\update-" + name + L".png"; gDemoOut = out.c_str(); paintUpd(uw); gDemoOut = nullptr; };
  for (auto& x : st) frame(x.e, 10000, 1500, x.name);
  frame(st[0].e, 10000, 2600 * 0.15 - 10000, L"plug-a"); frame(st[0].e, 10000, 2600 * 0.62 - 10000, L"plug-b");
  frame(st[4].e, 300, 0, L"complete-t300"); frame(st[4].e, 600, 0, L"complete-t600"); frame(st[3].e, 120, 0, L"enter-t120");
  gDemoNow = -1;
  // real frames on screen: the update window entering a step, then settled; the menu with a row hover
  { ShowWindow(uw, SW_SHOWNOACTIVATE); gEv = st[0].e; gShownGroup = -1; std::string res;
    auto bench = [&](HWND w, const char* name, double ms) { double t0 = ui::nowMs(), worst = 0; int n = 0;
      while (ui::nowMs() - t0 < ms) { double a = ui::nowMs(); ui::paintNow(w); worst = std::max(worst, ui::nowMs() - a); n++; }
      res += std::string(name) + ": " + std::to_string(ms / n) + " ms avg, " + std::to_string(worst) + " ms worst\n"; };
    bench(uw, "update entering", 320); bench(uw, "update settled", 400);
    ShowWindow(mw, SW_SHOWNOACTIVATE); bench(mw, "menu", 300);
    std::wstring f = dir + L"\\bench.txt"; FILE* fp = _wfopen(f.c_str(), L"w"); if (fp) { fputs(res.c_str(), fp); fclose(fp); } }
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 2 && !strcmp(argv[1], "--ui-demo")) { std::string d = argv[2]; return uiDemo(std::wstring(d.begin(), d.end())); }
  CreateMutexW(nullptr, TRUE, L"Local\\SteamlessController.Instance"); if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  wchar_t m[MAX_PATH]; GetModuleFileNameW(nullptr, m, MAX_PATH); gBin = m; gBin = gBin.substr(0, gBin.find_last_of(L'\\')); gRoot = gBin.substr(0, gBin.find_last_of(L'\\'));
  std::wstring log = gRoot + L"\\steamless.log";
  WIN32_FILE_ATTRIBUTE_DATA fa;
  if (GetFileAttributesExW(log.c_str(), GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow > (1u << 20))) MoveFileExW(log.c_str(), (gRoot + L"\\steamless.old.log").c_str(), MOVEFILE_REPLACE_EXISTING);
  _wfreopen(log.c_str(), L"a", stdout); _wfreopen(log.c_str(), L"a", stderr);
  SYSTEMTIME t; GetLocalTime(&t); std::printf("---- start %04d-%02d-%02d %02d:%02d:%02d\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); std::fflush(stdout);
  gStop = CreateEventW(0, TRUE, FALSE, 0);
  std::thread([] {
    ui::GdiplusSession gdip; HINSTANCE inst = GetModuleHandleW(nullptr); registerUi(inst);
    gTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    gTray = CreateWindowW(kTrayClass, ui::kAppName, 0, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!gTray) { std::printf("tray window failed (error %lu)\n", GetLastError()); std::fflush(stdout); }
    trayIcon(NIM_ADD); MSG msg; while (GetMessageW(&msg, 0, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
  }).detach();
  fw::gDir = gRoot + L"\\updater";
  std::thread([] { if (WaitForSingleObject(gStop, 120000) != WAIT_TIMEOUT) return; for (;;) { PostMessageW(gTray, WM_APP + 6, 0, 0); if (WaitForSingleObject(gStop, 24u * 3600 * 1000) != WAIT_TIMEOUT) return; } }).detach();  // 2 min after start, then daily
  int r = bridgeMain(argc, argv);
  NOTIFYICONDATAW nd{}; nd.cbSize = sizeof nd; nd.hWnd = gTray; nd.uID = 1; Shell_NotifyIconW(NIM_DELETE, &nd);
  std::printf("---- stop\n"); std::fflush(stdout); return r;
}
#else
static void trayStatus(bool) {}
int main(int argc, char** argv) { return bridgeMain(argc, argv); }
#endif
