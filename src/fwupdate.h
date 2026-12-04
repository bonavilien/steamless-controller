// Controller and Puck firmware updates without the Steam client (background build only, included from tray.h).
// Uses Valve's own updater, hardwareupdater.exe, and the firmware files Steam ships with it (bin\hardwareupdater), kept in
// <install>\updater. Sources, newest firmware wins: Steam's install folder (read only) and Steam's public client update
// list on Valve's server (bins_hardware_all = firmware + cfg, bins_hardware_win64 = the exe), checked against the list's
// SHA-256 and Valve's Authenticode signature on the exe.
// Install order is Steam's (steamui_system logs): Puck "--update-by-serial"; controller "--prep-by-serial", then the user
// plugs the controller into the PC with a USB-C cable (Steam's wizard text, HardwareUpdaterWizard_Wireless_Description;
// over the wireless link alone it never left "Triton ESB", tried twice 2026-12-04), it shows up as "Triton BL", then
// "--update-by-serial". While the updater runs the bridge stops mapping and sends nothing but keeps reading the Puck, as
// Steam keeps it open (gHold in main.cpp).
#pragma once
#include <winhttp.h>
#include <bcrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <atomic>
#include <functional>

namespace fw {

struct Unit { std::string name, serial, cur, upd; bool must = false; };
static std::wstring gDir;                         // <install>\updater
static std::mutex gLock;                          // one updater run at a time
static std::vector<Unit> gPending;                // last check result (guarded by gLock)
static std::atomic<bool> gBusy{false};

static void logLine(const char* s) { std::printf("fw: %s\n", s); std::fflush(stdout); }
static void logf(const char* f, ...) { char b[1024]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); logLine(b); }
static std::string narrow(const std::wstring& w) { std::string s; for (wchar_t c : w) s += c < 128 ? (char)c : '?'; return s; }
static std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
static bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Runs a program hidden, collects stdout+stderr; onLine gets each line as it arrives.
static DWORD run(const std::wstring& exe, const std::wstring& args, std::string& out, DWORD timeoutMs, const std::function<void(const std::string&)>& onLine = {}) {
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 0)) return (DWORD)-1;
  SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = wr; si.hStdInput = nullptr;
  PROCESS_INFORMATION pi; std::wstring cmd = L"\"" + exe + L"\" " + args; std::wstring dir = exe.substr(0, exe.find_last_of(L'\\'));
  BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi);
  CloseHandle(wr); if (!ok) { CloseHandle(rd); return (DWORD)-1; }
  ULONGLONG end = GetTickCount64() + timeoutMs; std::string line; char b[512]; DWORD n;
  for (;;) {
    DWORD avail = 0; if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;  // writer closed
    if (avail) { if (!ReadFile(rd, b, std::min<DWORD>(avail, sizeof b), &n, nullptr) || !n) break;
      for (DWORD i = 0; i < n; i++) { out += b[i]; if (b[i] == '\n') { if (onLine) onLine(line); line.clear(); } else if (b[i] != '\r') line += b[i]; } continue; }
    if (WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) { PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr); if (!avail) break; }
    if (GetTickCount64() > end) { TerminateProcess(pi.hProcess, 1); logLine("updater timed out"); break; }
  }
  if (!line.empty() && onLine) onLine(line);
  WaitForSingleObject(pi.hProcess, 5000); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(rd); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return code;
}

static std::string jstr(const std::string& o, const char* key) {  // value of "key": "..." or "key": literal
  size_t k = o.find(std::string("\"") + key + "\""); if (k == std::string::npos) return "";
  size_t c = o.find(':', k); if (c == std::string::npos) return ""; size_t s = o.find_first_not_of(" \t\r\n", c + 1); if (s == std::string::npos) return "";
  if (o[s] == '"') { size_t e = o.find('"', s + 1); return o.substr(s + 1, e - s - 1); }
  size_t e = o.find_first_of(",}\r\n", s); return o.substr(s, e - s);
}
static std::vector<Unit> parse(const std::string& json) {
  std::vector<Unit> u; size_t p = json.find("updates_available"); if (p == std::string::npos) return u;
  while ((p = json.find('{', p)) != std::string::npos) { size_t e = json.find('}', p); if (e == std::string::npos) break; std::string o = json.substr(p, e - p);
    Unit x{jstr(o, "Name"), jstr(o, "serial_number"), jstr(o, "current_ts"), jstr(o, "update_ts"), jstr(o, "must_update") == "true"};
    if (!x.serial.empty()) u.push_back(x); p = e; }
  return u;
}
static std::wstring exe() { return gDir + L"\\hardwareupdater.exe"; }
static bool check(std::vector<Unit>& out) {
  std::string o; DWORD c = run(exe(), L"--check-for-updates", o, 60000);
  if (c != 0 || o.find("updates_available") == std::string::npos) { logf("check failed (exit %lu): %.300s", c, o.c_str()); return false; }
  out = parse(o); return true;
}

// ---- trust checks
static bool signedByValve(const std::wstring& path) {
  WINTRUST_FILE_INFO fi{sizeof fi, path.c_str(), nullptr, nullptr}; GUID act = WINTRUST_ACTION_GENERIC_VERIFY_V2;
  WINTRUST_DATA wd{}; wd.cbStruct = sizeof wd; wd.dwUIChoice = WTD_UI_NONE; wd.fdwRevocationChecks = WTD_REVOKE_NONE; wd.dwUnionChoice = WTD_CHOICE_FILE;
  wd.pFile = &fi; wd.dwStateAction = WTD_STATEACTION_VERIFY;
  bool ok = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &act, &wd) == ERROR_SUCCESS;
  if (ok) { ok = false; CRYPT_PROVIDER_DATA* pd = WTHelperProvDataFromStateData(wd.hWVTStateData); CRYPT_PROVIDER_SGNR* sg = pd ? WTHelperGetProvSignerFromChain(pd, 0, FALSE, 0) : nullptr;
    if (sg && sg->csCertChain) { wchar_t n[256] = {}; CertGetNameStringW(sg->pasCertChain[0].pCert, CERT_NAME_ATTR_TYPE, 0, (void*)szOID_ORGANIZATION_NAME, n, 256); ok = !wcscmp(n, L"Valve Corp."); } }
  wd.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &act, &wd); return ok;
}
static std::string sha256(const std::string& data) {
  BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; unsigned char d[32]; std::string r;
  if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return r;
  if (!BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0)) { BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0); BCryptFinishHash(h, d, 32, 0); BCryptDestroyHash(h);
    char x[3]; for (auto c : d) { snprintf(x, 3, "%02x", c); r += x; } }
  BCryptCloseAlgorithmProvider(a, 0); return r;
}

// ---- firmware sets: a folder with hardwareupdater.exe, .cfg and .fw files. Newer = larger TRITON_FW_TS / PROTEUS_FW_TS.
static unsigned long long cfgKey(const std::wstring& dir) {
  FILE* f = _wfopen((dir + L"\\hardwareupdater.cfg").c_str(), L"rb"); if (!f) return 0; char l[256]; unsigned long t = 0, p = 0;
  while (fgets(l, sizeof l, f)) { if (!strncmp(l, "TRITON_FW_TS:", 13)) t = strtoul(l + 13, nullptr, 16); if (!strncmp(l, "PROTEUS_FW_TS:", 14)) p = strtoul(l + 14, nullptr, 16); }
  fclose(f); return (unsigned long long)std::max(t, p) << 32 | std::min(t, p);
}
// Copies a firmware set into gDir when it is complete, signed by Valve and newer than what is there.
static bool adopt(const std::wstring& src, const char* from) {
  if (!exists(src + L"\\hardwareupdater.exe") || !cfgKey(src)) return false;
  if (cfgKey(src) <= cfgKey(gDir) && exists(exe())) return false;
  if (!signedByValve(src + L"\\hardwareupdater.exe")) { logf("%s: hardwareupdater.exe is not signed by Valve, not used", from); return false; }
  CreateDirectoryW(gDir.c_str(), nullptr);
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((gDir + L"\\*.fw").c_str(), &fd);  // drop old firmware files
  if (h != INVALID_HANDLE_VALUE) { do DeleteFileW((gDir + L"\\" + fd.cFileName).c_str()); while (FindNextFileW(h, &fd)); FindClose(h); }
  h = FindFirstFileW((src + L"\\*").c_str(), &fd); int n = 0;
  if (h != INVALID_HANDLE_VALUE) { do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) n += CopyFileW((src + L"\\" + fd.cFileName).c_str(), (gDir + L"\\" + fd.cFileName).c_str(), FALSE) ? 1 : 0; while (FindNextFileW(h, &fd)); FindClose(h); }
  logf("firmware set from %s (%d files, cfg %llx)", from, n, cfgKey(gDir)); return true;
}
static std::wstring steamDir() {
  wchar_t b[MAX_PATH] = {}; DWORD n = sizeof b - 2;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, b, &n)) return L"";
  std::wstring s = b; for (auto& c : s) if (c == L'/') c = L'\\'; return s;
}

// ---- Valve's client update list (only when downloads are allowed)
static bool httpGet(const wchar_t* host, const std::wstring& path, std::string& out, size_t maxBytes) {
  HINTERNET s = WinHttpOpen(L"ScBridge/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0); if (!s) return false;
  HINTERNET c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0); HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
  bool ok = r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr);
  DWORD st = 0, sl = sizeof st; if (ok) ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &st, &sl, nullptr) && st == 200;
  while (ok) { DWORD n = 0; if (!WinHttpQueryDataAvailable(r, &n)) { ok = false; break; } if (!n) break; size_t o = out.size(); out.resize(o + n); DWORD rd = 0;
    if (!WinHttpReadData(r, out.data() + o, n, &rd)) { ok = false; break; } out.resize(o + rd); if (out.size() > maxBytes) { ok = false; break; } }
  if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s); if (!ok) logf("download failed: %s (status %lu)", narrow(path).c_str(), st); return ok;
}
static std::string vdfField(const std::string& m, const char* block, const char* key) {
  size_t b = m.find(std::string("\"") + block + "\""); if (b == std::string::npos) return ""; size_t e = m.find('}', b); std::string s = m.substr(b, e - b);
  size_t k = s.find(std::string("\"") + key + "\""); if (k == std::string::npos) return ""; size_t q1 = s.find('"', k + strlen(key) + 2), q2 = s.find('"', q1 + 1);
  return q1 == std::string::npos || q2 == std::string::npos ? "" : s.substr(q1 + 1, q2 - q1 - 1);
}
static const wchar_t* kHost = L"client-update.steamstatic.com";
static bool fetchFromValve() {
  std::string man; if (!httpGet(kHost, L"/steam_client_win64", man, 1 << 20)) return false;
  std::wstring stage = gDir + L".new"; std::string o;
  run(L"C:\\Windows\\System32\\cmd.exe", L"/d /c rmdir /s /q \"" + stage + L"\"", o, 20000); CreateDirectoryW(stage.c_str(), nullptr);
  std::string state; { FILE* f = _wfopen((gDir + L"\\source.txt").c_str(), L"rb"); if (f) { char b[512] = {}; fread(b, 1, sizeof b - 1, f); fclose(f); state = b; } }
  std::string newState;
  for (const char* pkg : {"bins_hardware_all", "bins_hardware_win64"}) {
    std::string file = vdfField(man, pkg, "file"), sha = vdfField(man, pkg, "sha2"); size_t size = strtoull(vdfField(man, pkg, "size").c_str(), nullptr, 10);
    if (file.empty() || sha.size() != 64 || !size || size > (64u << 20) || file.find_first_of("/\\") != std::string::npos) { logf("update list has no usable %s", pkg); return false; }
    newState += sha + "\n";
  }
  if (newState == state) return true;  // nothing new since the last download
  for (const char* pkg : {"bins_hardware_all", "bins_hardware_win64"}) {
    std::string file = vdfField(man, pkg, "file"), sha = vdfField(man, pkg, "sha2"), data;
    if (!httpGet(kHost, L"/" + wide(file), data, 64u << 20)) return false;
    if (sha256(data) != sha) { logf("%s: SHA-256 does not match Valve's list, discarded", pkg); return false; }
    std::wstring zip = stage + L"\\" + wide(pkg) + L".zip"; FILE* f = _wfopen(zip.c_str(), L"wb"); if (!f) return false; fwrite(data.data(), 1, data.size(), f); fclose(f);
    DWORD c = run(L"C:\\Windows\\System32\\tar.exe", L"-xf \"" + zip + L"\" -C \"" + stage + L"\"", o, 60000); DeleteFileW(zip.c_str());
    if (c) { logf("%s: could not unpack (tar exit %lu)", pkg, c); return false; }
    logf("downloaded %s (%zu bytes, SHA-256 ok)", pkg, data.size());
  }
  std::wstring set = stage + L"\\bin\\hardwareupdater";
  bool used = adopt(set, "Valve's update server");
  if (used || cfgKey(set) <= cfgKey(gDir)) { FILE* f = _wfopen((gDir + L"\\source.txt").c_str(), L"wb"); if (f) { fputs(newState.c_str(), f); fclose(f); } }
  run(L"C:\\Windows\\System32\\cmd.exe", L"/d /c rmdir /s /q \"" + stage + L"\"", o, 20000);
  return true;
}

// ---- refresh + check (safe while the bridge runs: the check only reads)
// On (agreed by the author 2026-12-04); an empty file <install>\updater\no-download turns downloads off.
static bool allowDownload() { return !exists(gDir + L"\\no-download"); }
static void refreshAndCheck(const std::function<void(const std::vector<Unit>&)>& onResult) {
  std::lock_guard<std::mutex> g(gLock); gBusy = true;
  std::wstring sd = steamDir(); if (!sd.empty()) adopt(sd + L"\\bin\\hardwareupdater", "the Steam folder");
  if (allowDownload()) fetchFromValve();
  std::vector<Unit> u;
  if (exists(exe())) { if (check(u)) { for (auto& x : u) logf("available: %s %s %s -> %s%s", x.name.c_str(), x.serial.c_str(), x.cur.c_str(), x.upd.c_str(), x.must ? " (required)" : ""); if (u.empty()) logLine("controller and Puck are up to date"); } }
  else logLine("no updater yet (needs Steam's folder or a download)");
  gPending = u; gBusy = false; onResult(u);
}

// ---- install: the bridge lets go of the controller, then Steam's sequence
static bool hold() { gHeld = true; SetEvent(gHold); return WaitForSingleObject(gHeldAck, 5000) == WAIT_OBJECT_0; }
static void unhold() { gHeld = false; SetEvent(gRescan); }
static bool step(const char* what, const std::string& serial, const std::function<void(const std::string&)>& progress) {
  std::string o; DWORD c = run(exe(), wide(std::string(what) + " " + serial), o, 300000, [&](const std::string& l) { logf("  %s", l.c_str()); progress(l); });
  bool ok = c == 0 && o.find("SUCCESS") != std::string::npos; if (!ok) logf("%s %s failed (exit %lu)", what, serial.c_str(), c); return ok;
}
static const Unit* find(const std::vector<Unit>& u, const char* name, const std::string& serial = "") {
  for (auto& x : u) if (x.name.find(name) != std::string::npos && (serial.empty() || x.serial == serial)) return &x; return nullptr;
}
// Install events for the update window. Wording on screen is Valve's (steamui HardwareUpdater strings).
enum class Phase { Puck, Prep, Plug, Controller, Complete, Failed, Cancelled, Nothing };
struct Event { Phase phase; int pct = -1; std::string from, to; bool controller = false; };  // controller: Complete included it
static int pctOf(const std::string& l) { return l.compare(0, 9, "PROGRESS:") ? -1 : atoi(l.c_str() + 9); }
static Event install(const std::function<void(const Event&)>& on, const std::atomic<bool>& cancel) {
  std::lock_guard<std::mutex> g(gLock); gBusy = true; Event res{Phase::Nothing};
  if (!hold()) logLine("bridge did not let go of the controller in time; continuing");
  Sleep(500);
  std::vector<Unit> u; bool ok = check(u);
  if (ok && !u.empty()) {
    int done = 0, failed = 0; bool cancelled = false, ctlDone = false;
    if (const Unit* p = find(u, "Proteus")) {  // Puck first, as Steam does
      std::string sn = p->serial; Event e{Phase::Puck, 0, p->cur, p->upd}; on(e);
      if (step("--update-by-serial", sn, [&](const std::string& l) { int v = pctOf(l); if (v >= 0) { e.pct = v; on(e); } })) done++; else failed++;
      Sleep(5000); check(u);  // the Puck restarts; the controller reconnects to it
    }
    if (const Unit* t = find(u, "Triton"); t && !failed) {
      // Steam's wizard (HardwareUpdaterWizard_Wireless_Description): a wireless controller is updated over a USB-C cable
      // plugged directly into the PC (the Puck's cable will do). After --prep-by-serial it shows up as "Triton BL" once
      // plugged in; a controller already on USB ("Triton USB") is flashed directly.
      std::string sn = t->serial, from = t->cur, to = t->upd; bool ready = t->name.find(" BL") != std::string::npos || t->name.find(" USB") != std::string::npos;
      if (!ready) { on(Event{Phase::Prep, -1, from, to}); if (step("--prep-by-serial", sn, [](const std::string&) {})) {
          on(Event{Phase::Plug, -1, from, to}); ULONGLONG t0 = GetTickCount64(); std::string last;
          while (!ready && !cancel && GetTickCount64() - t0 < 10 * 60 * 1000) { Sleep(1000); std::vector<Unit> v; if (!check(v)) continue; std::string s; for (auto& x : v) s += x.name + "; ";
            if (s != last) { logf("after prep %.0f s: %s", (GetTickCount64() - t0) / 1000.0, s.empty() ? "(nothing listed)" : s.c_str()); last = s; }
            ready = find(v, "Triton BL", sn) || find(v, "Triton USB", sn); }
          if (cancel && !ready) { cancelled = true; logLine("cancelled while waiting for the USB-C cable"); }
          else if (!ready) logLine("controller was not plugged in by USB within 10 minutes"); } }
      if (ready) { Event e{Phase::Controller, 0, from, to}; on(e);
        if (step("--update-by-serial", sn, [&](const std::string& l) { int v = pctOf(l); if (v >= 0) { e.pct = v; on(e); } })) { done++; ctlDone = true; } else failed++; }
      else if (!cancelled) failed++;
    }
    Sleep(3000); std::vector<Unit> left; check(left); gPending = left;
    res.phase = failed ? Phase::Failed : cancelled ? Phase::Cancelled : done ? Phase::Complete : Phase::Nothing; res.controller = ctlDone;
  }
  if (!ok) res.phase = Phase::Failed;
  static const char* names[] = {"puck", "prep", "plug", "controller", "complete", "failed", "cancelled", "nothing to update"};
  unhold(); gBusy = false; logf("install result: %s", names[(int)res.phase]); on(res); return res;
}

}  // namespace fw
