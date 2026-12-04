// Bridge core: event-driven Puck reader. One thread, overlapped HID reads, no polling.
// Periodic work: Lizard Mode keep-off every 3 s, only while a controller is connected and only with --drive.
#define _WIN32_WINNT 0x0A00
#define NTDDI_VERSION 0x0A000000
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <powrprof.h>
#include <initguid.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <deque>
#include <condition_variable>
#include "driver_sink.h"
#include "xpad.h"
#include "connect_seq.h"
#include "trackpad.h"
#include "layout.h"

static HANDLE gRescan, gSuspend, gResume, gStop, gHold, gHeldAck;  // gHold: close the controller so the firmware updater can use it
static volatile bool gHeld = false;
static bool gDriver = false, gDrive = false, gVerbose = false, gMouse = false, gShowButtons = false;

struct LogSink : XSink {
  XPad last; bool first = true;
  bool send(const XPad& p) override {
    if (first || !(p == last)) { std::printf("xpad b=%04x lt=%u rt=%u l=%d,%d r=%d,%d\n", p.buttons, p.lt, p.rt, p.lx, p.ly, p.rx, p.ry); first = false; last = p; std::fflush(stdout); }
    return true;
  }
};

// Sends haptic output reports from its own thread, so a slow write never delays reading the controller (input reports
// would pile up and be dropped on fast swipes). Keeps at most 4 pending reports; older ones are dropped.
struct HapticWriter {
  HANDLE h = nullptr; DWORD len = 0; std::thread th; std::mutex mu; std::condition_variable cv; std::deque<std::vector<uint8_t>> q; bool stop = false;
  void start(HANDLE src, DWORD outLen) {
    if (!DuplicateHandle(GetCurrentProcess(), src, GetCurrentProcess(), &h, 0, FALSE, DUPLICATE_SAME_ACCESS)) { h = nullptr; return; }
    len = outLen; th = std::thread([this] { run(); });
  }
  void push(std::vector<uint8_t> r) { if (!h) return; { std::lock_guard<std::mutex> l(mu); if (q.size() >= 4) q.pop_front(); q.push_back(std::move(r)); } cv.notify_one(); }
  void run() {
    OVERLAPPED w{}; w.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    for (;;) {
      std::vector<uint8_t> r; { std::unique_lock<std::mutex> l(mu); cv.wait(l, [this] { return stop || !q.empty(); }); if (stop) break; r = std::move(q.front()); q.pop_front(); }
      ULONGLONG t0 = GetTickCount64(); DWORD n = 0; ResetEvent(w.hEvent);
      if (!WriteFile(h, r.data(), len, &n, &w) && GetLastError() == ERROR_IO_PENDING) { if (WaitForSingleObject(w.hEvent, 500) != WAIT_OBJECT_0) CancelIoEx(h, &w); GetOverlappedResult(h, &w, &n, TRUE); }
      if (gVerbose) { ULONGLONG dt = GetTickCount64() - t0; if (dt > 4) std::printf("haptic write took %llu ms\n", dt); }
    }
    CloseHandle(w.hEvent);
  }
  ~HapticWriter() { if (th.joinable()) { { std::lock_guard<std::mutex> l(mu); stop = true; } cv.notify_one(); CancelIoEx(h, nullptr); th.join(); } if (h) CloseHandle(h); }
};

struct Dev {
  std::wstring path; HANDLE h = INVALID_HANDLE_VALUE; OVERLAPPED ov{}; uint8_t buf[64]; DWORD inLen = 0, featLen = 0, outLen = 0;
  bool connected = false, pending = false; ULONGLONG nextLizard = 0; triton::State st;
  bool open(const std::wstring& p) {
    path = p;
    h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    PHIDP_PREPARSED_DATA pp; HIDP_CAPS c;
    if (!HidD_GetPreparsedData(h, &pp)) return false;
    bool ok = HidP_GetCaps(pp, &c) == HIDP_STATUS_SUCCESS && c.UsagePage == 0xFF00 && c.Usage == 1; HidD_FreePreparsedData(pp);
    if (!ok || c.InputReportByteLength > sizeof buf) return false;
    inLen = c.InputReportByteLength; featLen = c.FeatureReportByteLength; outLen = c.OutputReportByteLength;
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return true;
  }
  bool startRead() { ResetEvent(ov.hEvent); DWORD n; if (ReadFile(h, buf, inLen, &n, &ov) || GetLastError() == ERROR_IO_PENDING) return pending = true; return false; }
  void lizardOff() {  // feature report 1: SET_SETTINGS_VALUES, setting 9 (LIZARD_MODE) = 0
    if (!gDrive || featLen == 0) return;
    std::vector<uint8_t> f(featLen, 0); const uint8_t m[] = {1, 0x87, 3, 9, 0, 0};
    std::memcpy(f.data(), m, sizeof m);
    if (!HidD_SetFeature(h, f.data(), (ULONG)f.size())) std::fprintf(stderr, "lizard-off failed %lu\n", GetLastError());
    else { std::printf("lizard off sent\n"); std::fflush(stdout); }
  }
  // Feature 0x83 GET_ATTRIBUTES_VALUES, as Steam sends it when a controller connects (0x68f410). Reply: 5-byte entries (tag u8, value u32).
  bool readAttributes() {
    if (!gDrive || featLen < 4) return false;
    std::vector<uint8_t> f(featLen, 0); f[0] = 1; f[1] = 0x83; f[2] = 0;
    if (!HidD_SetFeature(h, f.data(), (ULONG)f.size())) { std::fprintf(stderr, "attributes request failed %lu\n", GetLastError()); return false; }
    for (int tries = 0; tries < 5; tries++) {
      std::fill(f.begin(), f.end(), 0); f[0] = 1;
      if (HidD_GetFeature(h, f.data(), (ULONG)f.size()) && f[1] == 0x83 && f[2]) {
        static const char* names[] = {"unique_id", "product_id", "capabilities", "firmware_version", "firmware_build_time", "radio_fw_build_time", "radio_id0", "radio_id1", "dongle_fw_build_time", "board_revision", "bootloader_build_time", "connection_interval_us"};
        for (int i = 0; i + 5 <= f[2] && 3 + i + 5 <= (int)f.size(); i += 5) {
          uint8_t tag = f[3 + i]; uint32_t v; std::memcpy(&v, &f[4 + i], 4);
          std::printf("attribute %u %s = %u (0x%08X)\n", tag, tag < 12 ? names[tag] : "?", v, v);
        }
        std::fflush(stdout); return true;
      }
      Sleep(2);
    }
    std::fprintf(stderr, "no attributes reply\n"); return false;
  }
  // Replays Steam's captured connection sequence (src/connect_seq.h, docs/06-steam-runtime-capture.md) on this slot.
  void connectSequence() {
    if (!gDrive || featLen < 4) return;
    for (const auto& s : kConnectSeq) {
      bool ok;
      if (s.kind == 'F') {
        std::vector<uint8_t> f(featLen, 0); std::memcpy(f.data(), s.bytes, std::min<size_t>(s.len, featLen));
        ok = HidD_SetFeature(h, f.data(), (ULONG)f.size());
        if (ok && s.readReply) {
          for (int tries = 0; tries < 5; tries++) {
            std::fill(f.begin(), f.end(), 0); f[0] = 1;
            if (HidD_GetFeature(h, f.data(), (ULONG)f.size()) && f[1] == s.bytes[1]) {
              std::printf("reply %02x:", f[1]); for (int i = 2; i < 3 + f[2] && i < (int)f.size(); i++) std::printf(" %02x", f[i]); std::printf("\n");
              break;
            }
            Sleep(2);
          }
        }
      } else {
        if (outLen == 0) continue;
        std::vector<uint8_t> o(outLen, 0); std::memcpy(o.data(), s.bytes, std::min<size_t>(s.len, outLen));
        OVERLAPPED w{}; w.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); DWORD n = 0;
        ok = WriteFile(h, o.data(), outLen, &n, &w) || (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(h, &w, &n, TRUE));
        CloseHandle(w.hEvent);
      }
      std::printf("%c %02x %02x %s\n", s.kind, s.bytes[0], s.len > 1 ? s.bytes[1] : 0, ok ? "ok" : "FAILED");
      Sleep(2);
    }
    std::fflush(stdout);
  }
  // HAPTIC_COMMAND as Steam sends it: 82 side type gain (docs/11). Ticks: type 1, gain -9 dB (F7); clicks: type 1, gain 0.
  std::unique_ptr<HapticWriter> hw;
  void haptic(uint8_t side, int8_t gain) {
    if (!gDrive || outLen < 4) return;
    if (!hw) { hw = std::make_unique<HapticWriter>(); hw->start(h, outLen); }
    std::vector<uint8_t> o(outLen, 0); o[0] = 0x82; o[1] = side; o[2] = 1; o[3] = (uint8_t)gain;
    hw->push(std::move(o));
  }
  ~Dev() {
    hw.reset(); if (h != INVALID_HANDLE_VALUE) { CancelIoEx(h, &ov); DWORD n; if (pending) GetOverlappedResult(h, &ov, &n, TRUE); CloseHandle(h); } if (ov.hEvent) CloseHandle(ov.hEvent); }
};

static std::vector<std::wstring> enumerate() {
  GUID g; HidD_GetHidGuid(&g); std::vector<std::wstring> out; ULONG n = 0;
  if (CM_Get_Device_Interface_List_SizeW(&n, &g, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return out;
  std::vector<wchar_t> b(n);
  if (CM_Get_Device_Interface_ListW(&g, nullptr, b.data(), n, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return out;
  for (wchar_t* p = b.data(); *p; p += wcslen(p) + 1) {
    std::wstring s = p; for (auto& c : s) c = towlower(c);
    if (s.find(L"vid_28de&pid_1304&mi_") == std::wstring::npos) continue;
    int mi = s[s.find(L"&mi_") + 5] - L'0';
    if (mi >= 2 && mi <= 5) out.push_back(p);  // per-slot vendor collections; usage page is checked on open
  }
  return out;
}

static DWORD CALLBACK onPnp(HCMNOTIFICATION, PVOID, CM_NOTIFY_ACTION, PCM_NOTIFY_EVENT_DATA, DWORD) { SetEvent(gRescan); return ERROR_SUCCESS; }
static ULONG CALLBACK onPower(PVOID, ULONG type, PVOID) { if (type == PBT_APMSUSPEND) SetEvent(gSuspend); else if (type == PBT_APMRESUMEAUTOMATIC) SetEvent(gResume); return 0; }
static BOOL WINAPI onCtrl(DWORD) { SetEvent(gStop); Sleep(500); return TRUE; }

static void trayStatus(bool connected);
static int bridgeMain(int argc, char** argv) {
  for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--drive")) gDrive = true; if (!strcmp(argv[i], "--driver")) gDriver = true; if (!strcmp(argv[i], "--mouse")) gMouse = true; if (!strcmp(argv[i], "--show-buttons")) gShowButtons = true; if (!strcmp(argv[i], "-v")) gVerbose = true; }
  gRescan = CreateEventW(0, FALSE, TRUE, 0); gSuspend = CreateEventW(0, FALSE, FALSE, 0); gResume = CreateEventW(0, FALSE, FALSE, 0); if (!gStop) gStop = CreateEventW(0, TRUE, FALSE, 0); if (!gHold) { gHold = CreateEventW(0, FALSE, FALSE, 0); gHeldAck = CreateEventW(0, FALSE, FALSE, 0); }
  SetConsoleCtrlHandler(onCtrl, TRUE);
#ifdef SCB_TRAY
  gDrive = gDriver = true;  // background build: always drives the controller and the XInput pad driver
#endif
  CM_NOTIFY_FILTER f{}; f.cbSize = sizeof f; f.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE; HidD_GetHidGuid(&f.u.DeviceInterface.ClassGuid);
  HCMNOTIFICATION hn; CM_Register_Notification(&f, nullptr, onPnp, &hn);
  struct { ULONG(CALLBACK* cb)(PVOID, ULONG, PVOID); PVOID ctx; } sp{onPower, nullptr}; HPOWERNOTIFY hp; PowerRegisterSuspendResumeNotification(2, (HANDLE)&sp, &hp);

  LogSink log; DriverSink drv; XSink& sink = gDriver ? (XSink&)drv : (XSink&)log; std::vector<std::unique_ptr<Dev>> devs; Dev* active = nullptr;
  pad::AbsoluteMouse padMouse; LARGE_INTEGER qf; QueryPerformanceFrequency(&qf); const double qpcFreq = (double)qf.QuadPart;
  // Layout file: --layout <path>, default <exe folder>\..\config\layout.ini; reloaded when its folder changes.
  std::wstring layPath;
  for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--layout")) { int n = MultiByteToWideChar(CP_ACP, 0, argv[i + 1], -1, nullptr, 0); layPath.resize(n); MultiByteToWideChar(CP_ACP, 0, argv[i + 1], -1, layPath.data(), n); layPath.resize(n - 1); }
  if (layPath.empty()) { wchar_t m[MAX_PATH]; GetModuleFileNameW(nullptr, m, MAX_PATH); std::wstring e = m; e = e.substr(0, e.find_last_of(L'\\')); layPath = e.substr(0, e.find_last_of(L'\\')) + L"\\config\\layout.ini"; }
  layout::Layout lay; layout::Mapper mapper; bool haveLayout = false;
  auto loadLayout = [&]() { std::string err; layout::Layout n; if (layout::load(layPath.c_str(), n, err)) { lay = n; haveLayout = true; std::printf("layout loaded: %ls\n", layPath.c_str()); } else std::printf("layout not found: %ls (built-in mapping)\n", layPath.c_str()); if (!err.empty()) std::printf("layout warnings:\n%s", err.c_str()); std::fflush(stdout); };
  loadLayout();
  HANDLE layWatch = FindFirstChangeNotificationW(layPath.substr(0, layPath.find_last_of(L'\\')).c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
  if (layWatch == INVALID_HANDLE_VALUE) layWatch = CreateEventW(0, TRUE, FALSE, 0);  // never signalled
  auto release = [&](const char* why) { padMouse = pad::AbsoluteMouse(); mapper.releaseAll(); if (active) { std::printf("release: %s\n", why); std::fflush(stdout); active->connected = false; active = nullptr; trayStatus(false); } if (gDriver) drv.detach(); else sink.neutral(); };
  for (;;) {
    std::vector<HANDLE> w{gStop, gRescan, gSuspend, gResume, layWatch, gHold}; for (auto& d : devs) w.push_back(d->ov.hEvent);
    DWORD to = INFINITE; if (gDrive && active) { ULONGLONG now = GetTickCount64(); to = active->nextLizard > now ? (DWORD)(active->nextLizard - now) : 0; }
    DWORD r = WaitForMultipleObjects((DWORD)w.size(), w.data(), FALSE, to);
    if (r == WAIT_TIMEOUT) { active->lizardOff(); active->nextLizard = GetTickCount64() + 3000; continue; }
    if (r == WAIT_OBJECT_0) { release("stop"); return 0; }
    if (r == WAIT_OBJECT_0 + 2) { release("suspend"); continue; }
    if (r == WAIT_OBJECT_0 + 3 || r == WAIT_OBJECT_0 + 1) {
      auto present = enumerate();
      for (size_t i = 0; i < devs.size();) { bool ok = false; for (auto& p : present) ok |= p == devs[i]->path;
        if (!ok) { if (active == devs[i].get()) release("interface gone"); devs.erase(devs.begin() + i); } else i++; }
      for (auto& p : present) { bool have = false; for (auto& d : devs) have |= d->path == p; if (have) continue;
        auto d = std::make_unique<Dev>(); if (d->open(p) && d->startRead()) { if (gVerbose) std::printf("open %ls\n", p.c_str()); devs.push_back(std::move(d)); } }
      continue;
    }
    if (r == WAIT_OBJECT_0 + 4) { FindNextChangeNotification(layWatch); Sleep(50); mapper.releaseAll(); loadLayout(); continue; }
    if (r == WAIT_OBJECT_0 + 5) { release("firmware update"); SetEvent(gHeldAck); continue; }  // keeps reading (Steam keeps the Puck open during updates) but sends nothing
    size_t idx = r - WAIT_OBJECT_0 - 6; if (idx >= devs.size()) return 1;
    Dev& d = *devs[idx]; DWORD n = 0; d.pending = false;
    if (!GetOverlappedResult(d.h, &d.ov, &n, FALSE)) { if (active == &d) release("read error"); devs.erase(devs.begin() + idx); SetEvent(gRescan); continue; }
    if (gHeld) { if (!d.startRead()) { devs.erase(devs.begin() + idx); SetEvent(gRescan); } continue; }  // firmware update: read and drop
    switch (triton::parse(d.buf, n, d.st)) {
      case triton::Kind::Connect: if (!d.connected) { d.connected = true; } break;
      case triton::Kind::Disconnect: if (active == &d) release("controller disconnected"); d.connected = false; break;
      case triton::Kind::State:
        if (!active) { active = &d; d.connected = true; d.nextLizard = 0; std::printf("controller active\n"); std::fflush(stdout); d.connectSequence(); trayStatus(true); }
        if (active == &d) {
          if (gShowButtons) {  // prints which named inputs are held, on change (for identifying physical buttons)
            static uint32_t last = 0; uint32_t mask = 0; for (auto& b : layout::kButtons) mask |= b.bit;
            uint32_t now = d.st.buttons & mask;
            if (now != last) { std::printf("buttons:"); for (auto& b : layout::kButtons) if (now & b.bit) std::printf(" %s", b.name); std::printf("\n"); std::fflush(stdout); last = now; }
          }
          LARGE_INTEGER qn; QueryPerformanceCounter(&qn);
          sink.send(haveLayout ? mapper.apply(lay, d.st, qn.QuadPart / qpcFreq) : mapStandard(d.st));
          const bool hap = !haveLayout || lay.haptics;
          if (hap && haveLayout) { if (mapper.clickEdges & 1) d.haptic(0, 0); if (mapper.clickEdges & 2) d.haptic(1, 0); }
          if (gMouse || (haveLayout && mapper.rpadMouse)) {  // right trackpad As Mouse (src/trackpad.h)
            LARGE_INTEGER q; QueryPerformanceCounter(&q);
            pad::Counts c = padMouse.step(d.st.buttons & triton::RPAD_TOUCH, d.st.rpx, d.st.rpy, q.QuadPart * 1e6 / qpcFreq);
            if (c.tick && hap) d.haptic(1, -9);
            if (c.dx || c.dy) { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dx = c.dx; in.mi.dy = c.dy; in.mi.dwFlags = MOUSEEVENTF_MOVE; SendInput(1, &in, sizeof in); }
          }
        }
        break;
      default: break;
    }
    if (!d.startRead()) { if (active == &d) release("read start failed"); devs.erase(devs.begin() + idx); SetEvent(gRescan); }
  }
}
#include "tray.h"
