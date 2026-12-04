// Steamless Controller setup: one exe (runs as administrator) that carries the app, the settings app, the default
// layout and the XInput pad driver package, and installs them for the signed-in user:
//   files     %LOCALAPPDATA%\Programs\Steamless Controller\{bin, config, driver, updater}, uninstall.exe (a copy of this exe)
//   migration from "Steam Controller Bridge" (0.2): stops it, keeps layout.ini and the updater folder, removes the rest
//   driver    signs the catalog with a new local certificate (private key deleted right after, public part trusted in
//             LocalMachine Root + TrustedPublisher), creates the device root\ScBridgePad and installs the driver on it.
//             Skipped when that device already runs the same driver version.
//   autostart HKCU Run value, so the bridge starts at sign-in (no console, notification-area icon)
//   uninstall entry in Settings > Apps (HKCU), which runs "uninstall.exe /uninstall" and removes all of the above.
// Options: /uninstall, /quiet (no message boxes).
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shldisp.h>
#include <shlguid.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cwchar>

static const wchar_t* kName = L"Steamless Controller";
static const wchar_t* kOldName = L"Steam Controller Bridge";  // 0.2 and earlier
static const wchar_t* kVersion = L"0.3.0";
static const wchar_t* kExe = L"Steamless Controller.exe";
static const wchar_t* kSettingsExe = L"Steamless Controller Settings.exe";
static const wchar_t* kHwId = L"root\\ScBridgePad";
static const wchar_t* kCertName = L"Steam Controller Bridge (local)";
static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kUninstKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SteamlessController";
static const wchar_t* kOldUninstKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\SteamControllerBridge";
enum { R_BRIDGE = 101, R_SETTINGS, R_LAYOUT, R_DRV_DLL, R_DRV_INF, R_DRV_CAT };

static std::wstring gRoot; static FILE* gLog; static bool gQuiet = false; static std::wstring gErr;
static void logf(const wchar_t* f, ...) {
  va_list a; va_start(a, f); wchar_t b[1024]; vswprintf(b, 1024, f, a); va_end(a);
  if (gLog) { fwprintf(gLog, L"%ls\n", b); fflush(gLog); }
}
static bool fail(const wchar_t* what, DWORD e = GetLastError()) {
  wchar_t b[512]; swprintf(b, 512, L"%ls (error %lu, 0x%08lx)", what, e, e); logf(L"FAILED: %ls", b); if (gErr.empty()) gErr = b; return false;
}
static int box(const wchar_t* text, UINT flags) { return gQuiet ? IDYES : MessageBoxW(nullptr, text, kName, flags | MB_SETFOREGROUND); }

static bool writeRes(int id, const std::wstring& path) {
  HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA); if (!r) return fail(L"payload missing");
  DWORD n = SizeofResource(nullptr, r); const void* p = LockResource(LoadResource(nullptr, r));
  HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return fail((L"cannot write " + path).c_str());
  DWORD w = 0; BOOL ok = WriteFile(h, p, n, &w, nullptr) && w == n; CloseHandle(h);
  if (!ok) return fail((L"cannot write " + path).c_str());
  logf(L"wrote %ls (%lu bytes)", path.c_str(), n); return true;
}

// Closes a running bridge (its notification-area window) and waits for it to exit.
static void stopBridge() {
  for (int i = 0; i < 6; i++) {
    HWND w = FindWindowW(L"SteamlessControllerTray", nullptr); if (!w) w = FindWindowW(L"ScBridgeTray", nullptr); if (!w) return;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid); HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
    PostMessageW(w, WM_CLOSE, 0, 0);
    if (p) { if (WaitForSingleObject(p, 5000) == WAIT_TIMEOUT) { TerminateProcess(p, 1); WaitForSingleObject(p, 2000); logf(L"bridge did not quit, ended it"); } else logf(L"stopped the running bridge"); CloseHandle(p); }
    else Sleep(1000);
  }
}

// Every device (present or not) whose hardware id list holds root\ScBridgePad.
template <class F> static void forEachPad(F f) {
  HDEVINFO di = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES); if (di == INVALID_HANDLE_VALUE) return;
  SP_DEVINFO_DATA dd{sizeof dd};
  for (DWORD i = 0; SetupDiEnumDeviceInfo(di, i, &dd); i++) {
    wchar_t ids[1024] = {}; if (!SetupDiGetDeviceRegistryPropertyW(di, &dd, SPDRP_HARDWAREID, nullptr, (BYTE*)ids, sizeof ids - 4, nullptr)) continue;
    for (wchar_t* s = ids; *s; s += wcslen(s) + 1) if (!_wcsicmp(s, kHwId)) { f(di, dd); break; }
  }
  SetupDiDestroyDeviceInfoList(di);
}
static std::wstring installedVersion() {
  std::wstring v; bool found = false;
  forEachPad([&](HDEVINFO di, SP_DEVINFO_DATA& dd) {
    found = true; HKEY k = SetupDiOpenDevRegKey(di, &dd, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ); if (k == INVALID_HANDLE_VALUE) return;
    wchar_t b[64] = {}; DWORD n = sizeof b - 2; if (RegQueryValueExW(k, L"DriverVersion", nullptr, nullptr, (BYTE*)b, &n) == ERROR_SUCCESS) v = b; RegCloseKey(k);
  });
  return found && v.empty() ? L"(no driver)" : v;
}
static std::wstring infVersion(const std::wstring& inf) {
  wchar_t b[128] = {}; GetPrivateProfileStringW(L"Version", L"DriverVer", L"", b, 128, inf.c_str());
  std::wstring s = b; size_t c = s.find(L','); s = c == std::wstring::npos ? L"" : s.substr(c + 1);
  while (!s.empty() && iswspace(s.front())) s.erase(0, 1); while (!s.empty() && iswspace(s.back())) s.pop_back(); return s;
}

static DWORD run(std::wstring cmd, const wchar_t* dir = nullptr) {
  STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi;
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir, &si, &pi)) return (DWORD)-1;
  WaitForSingleObject(pi.hProcess, 120000); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return code;
}

// Signs the catalog with a new self-signed certificate whose private key is deleted right after (Windows PowerShell's
// certificate cmdlets, part of Windows). Output goes to driver\sign.log.
static const char* kSignPs1 = R"PS(param([string]$Cat, [string]$Log)
$ErrorActionPreference = 'Stop'
try {
  $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=Steam Controller Bridge (local)' -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable -KeyLength 3072 -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(20)
  $cer = Join-Path $env:TEMP "scb-$($cert.Thumbprint).cer"
  try {
    Export-Certificate -Cert $cert -FilePath $cer | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
    $sig = Set-AuthenticodeSignature -FilePath $Cat -Certificate $cert -HashAlgorithm SHA256
    if ($sig.Status -ne 'Valid') { throw "catalog signature: $($sig.Status) $($sig.StatusMessage)" }
  } finally {
    Remove-Item "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey -ErrorAction SilentlyContinue
    Remove-Item $cer -ErrorAction SilentlyContinue
  }
  if (Test-Path "Cert:\LocalMachine\My\$($cert.Thumbprint)") { throw 'private key was not deleted' }
  "signed with $($cert.Thumbprint)" | Out-File $Log -Encoding utf8
  exit 0
} catch { "$_" | Out-File $Log -Encoding utf8; exit 1 }
)PS";

static bool installDriver(const std::wstring& drv) {
  const std::wstring inf = drv + L"\\scbpad.inf", have = installedVersion(), want = infVersion(inf);
  logf(L"driver: installed '%ls', package '%ls'", have.c_str(), want.c_str());
  if (!have.empty() && have == want) { logf(L"driver already up to date"); return true; }
  // sign
  std::wstring ps1 = drv + L"\\sign.ps1", slog = drv + L"\\sign.log";
  { FILE* f = _wfopen(ps1.c_str(), L"wb"); if (!f) return fail(L"cannot write sign.ps1"); fputs(kSignPs1, f); fclose(f); }
  wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
  DWORD code = run(L"\"" + std::wstring(sys) + L"\\WindowsPowerShell\\v1.0\\powershell.exe\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + ps1 + L"\" -Cat \"" + drv + L"\\scbpad.cat\" -Log \"" + slog + L"\"");
  DeleteFileW(ps1.c_str());
  if (code != 0) return fail(L"signing the driver catalog failed, see driver\\sign.log", code);
  logf(L"catalog signed");
  // create the root-enumerated device if there is none
  if (have.empty()) {
    GUID cls; wchar_t clsName[64];
    if (!SetupDiGetINFClassW(inf.c_str(), &cls, clsName, 64, nullptr)) return fail(L"cannot read the driver class");
    HDEVINFO di = SetupDiCreateDeviceInfoList(&cls, nullptr); if (di == INVALID_HANDLE_VALUE) return fail(L"SetupDiCreateDeviceInfoList");
    SP_DEVINFO_DATA dd{sizeof dd}; wchar_t hw[64] = {}; wcscpy(hw, kHwId);  // double-NUL-terminated list
    bool ok = SetupDiCreateDeviceInfoW(di, clsName, &cls, nullptr, nullptr, DICD_GENERATE_ID, &dd)
           && SetupDiSetDeviceRegistryPropertyW(di, &dd, SPDRP_HARDWAREID, (BYTE*)hw, (DWORD)((wcslen(hw) + 2) * sizeof(wchar_t)))
           && SetupDiCallClassInstaller(DIF_REGISTERDEVICE, di, &dd);
    DWORD e = GetLastError(); SetupDiDestroyDeviceInfoList(di);
    if (!ok) return fail(L"cannot create the pad device", e);
    logf(L"device created");
  }
  BOOL reboot = FALSE;
  if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, kHwId, inf.c_str(), INSTALLFLAG_FORCE, &reboot)) return fail(L"driver install failed");
  logf(L"driver installed%ls", reboot ? L" (restart needed)" : L"");
  return true;
}

static void removeDriver() {
  forEachPad([](HDEVINFO di, SP_DEVINFO_DATA& dd) { if (SetupDiCallClassInstaller(DIF_REMOVE, di, &dd)) logf(L"removed a pad device"); else logf(L"could not remove a pad device (%lu)", GetLastError()); });
  wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH); std::wstring dir = std::wstring(win) + L"\\INF\\";
  WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"oem*.inf").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return;
  do {
    std::wstring p = dir + fd.cFileName; DWORD n = 0;
    if (!SetupGetInfInformationW(p.c_str(), INFINFO_INF_NAME_IS_ABSOLUTE, nullptr, 0, &n)) continue;
    std::vector<BYTE> buf(n); auto* info = (PSP_INF_INFORMATION)buf.data();
    if (!SetupGetInfInformationW(p.c_str(), INFINFO_INF_NAME_IS_ABSOLUTE, info, n, nullptr)) continue;
    SP_ORIGINAL_FILE_INFO_W of{sizeof of};
    if (SetupQueryInfOriginalFileInformationW(info, 0, nullptr, &of) && !_wcsicmp(of.OriginalInfName, L"scbpad.inf")) {
      if (SetupUninstallOEMInfW(fd.cFileName, SUOI_FORCEDELETE, nullptr)) logf(L"removed driver package %ls", fd.cFileName); else logf(L"could not remove %ls (%lu)", fd.cFileName, GetLastError());
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

static void removeCerts() {
  for (const wchar_t* s : {L"Root", L"TrustedPublisher", L"My"}) {
    HCERTSTORE st = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, s); if (!st) continue;
    PCCERT_CONTEXT c = nullptr; int n = 0;
    while ((c = CertFindCertificateInStore(st, X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_STR_W, kCertName, c))) {
      wchar_t cn[256] = {}; CertGetNameStringW(c, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, cn, 256);
      if (wcscmp(cn, kCertName)) continue;  // exact name only
      if (CertDeleteCertificateFromStore(CertDuplicateCertificateContext(c))) n++;
    }
    CertCloseStore(st, 0); if (n) logf(L"removed %d certificate(s) from %ls", n, s);
  }
}

static void setStr(HKEY k, const wchar_t* name, const std::wstring& v) { RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t))); }
static void setDword(HKEY k, const wchar_t* name, DWORD v) { RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v); }

// Starts a program as the signed-in user without administrator rights, through the desktop's shell
// (this setup itself runs elevated, and the bridge must not).
static bool launchUnelevated(const std::wstring& exe, const std::wstring& dir) {
  bool ok = false; CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  IShellWindows* sw = nullptr; IDispatch* disp = nullptr; IServiceProvider* sp = nullptr; IShellBrowser* sb = nullptr; IShellView* sv = nullptr;
  IDispatch* bg = nullptr; IShellFolderViewDual* fv = nullptr; IDispatch* app = nullptr; IShellDispatch2* sd = nullptr;
  VARIANT empty; VariantInit(&empty); long hwnd = 0;
  if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_IShellWindows, (void**)&sw))
      && sw->FindWindowSW(&empty, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &disp) == S_OK
      && SUCCEEDED(disp->QueryInterface(IID_IServiceProvider, (void**)&sp))
      && SUCCEEDED(sp->QueryService(SID_STopLevelBrowser, IID_IShellBrowser, (void**)&sb))
      && SUCCEEDED(sb->QueryActiveShellView(&sv))
      && SUCCEEDED(sv->GetItemObject(SVGIO_BACKGROUND, IID_IDispatch, (void**)&bg))
      && SUCCEEDED(bg->QueryInterface(IID_IShellFolderViewDual, (void**)&fv))
      && SUCCEEDED(fv->get_Application(&app))
      && SUCCEEDED(app->QueryInterface(IID_IShellDispatch2, (void**)&sd))) {
    BSTR file = SysAllocString(exe.c_str()); VARIANT vdir; VariantInit(&vdir); vdir.vt = VT_BSTR; vdir.bstrVal = SysAllocString(dir.c_str());
    VARIANT vshow; VariantInit(&vshow); vshow.vt = VT_I4; vshow.lVal = SW_SHOWNORMAL;
    ok = SUCCEEDED(sd->ShellExecute(file, empty, vdir, empty, vshow));
    SysFreeString(file); VariantClear(&vdir);
  }
  for (IUnknown* u : std::initializer_list<IUnknown*>{sd, app, fv, bg, sv, sb, sp, disp, sw}) if (u) u->Release();
  CoUninitialize(); return ok;
}

static std::wstring userPrograms() {
  PWSTR p = nullptr; std::wstring r;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserProgramFiles, KF_FLAG_CREATE, nullptr, &p))) r = p; CoTaskMemFree(p); return r;
}

static bool isDir(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
// Moves what is worth keeping from a "Steam Controller Bridge" install (layout.ini, the updater folder) and removes the rest.
static void migrateOld(const std::wstring& cfg) {
  std::wstring old = gRoot.substr(0, gRoot.find_last_of(L'\\') + 1) + kOldName;
  HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, kOldName); RegCloseKey(k); }
  RegDeleteTreeW(HKEY_CURRENT_USER, kOldUninstKey);
  if (!isDir(old)) return;
  logf(L"found %ls", old.c_str());
  if (GetFileAttributesW((cfg + L"\\layout.ini").c_str()) == INVALID_FILE_ATTRIBUTES && CopyFileW((old + L"\\config\\layout.ini").c_str(), (cfg + L"\\layout.ini").c_str(), TRUE)) logf(L"kept your layout.ini");
  if (!isDir(gRoot + L"\\updater") && MoveFileExW((old + L"\\updater").c_str(), (gRoot + L"\\updater").c_str(), 0)) logf(L"kept the firmware updater files");
  wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH);
  DWORD c = run(L"cmd.exe /d /c rmdir /s /q \"" + old + L"\"", win); logf(L"removed the old folder (%lu)", c);
}

static int install() {
  if (box(L"Install Steamless Controller?\n\nThis adds the app, its controller driver and a start at sign-in. Uninstall it from Settings > Apps.", MB_YESNO | MB_ICONQUESTION) != IDYES) return 1;
  stopBridge();
  const std::wstring bin = gRoot + L"\\bin", cfg = gRoot + L"\\config", drv = gRoot + L"\\driver";
  for (auto& d : {gRoot, bin, cfg, drv}) CreateDirectoryW(d.c_str(), nullptr);
  gLog = _wfopen((gRoot + L"\\setup.log").c_str(), L"w, ccs=UTF-8");
  SYSTEMTIME t; GetLocalTime(&t); logf(L"setup %ls, %04d-%02d-%02d %02d:%02d", kVersion, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
  migrateOld(cfg);
  bool ok = writeRes(R_BRIDGE, bin + L"\\" + kExe) && writeRes(R_SETTINGS, bin + L"\\" + kSettingsExe)
         && writeRes(R_DRV_DLL, drv + L"\\scbpad.dll") && writeRes(R_DRV_INF, drv + L"\\scbpad.inf") && writeRes(R_DRV_CAT, drv + L"\\scbpad.cat");
  const std::wstring lay = cfg + L"\\layout.ini";
  if (ok) { if (GetFileAttributesW(lay.c_str()) == INVALID_FILE_ATTRIBUTES) ok = writeRes(R_LAYOUT, lay); else logf(L"kept your layout.ini"); }
  wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
  if (ok && _wcsicmp(self, (gRoot + L"\\uninstall.exe").c_str()) && !CopyFileW(self, (gRoot + L"\\uninstall.exe").c_str(), FALSE)) ok = fail(L"cannot copy uninstall.exe");
  if (ok) ok = installDriver(drv);
  if (ok) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) { setStr(k, kName, L"\"" + bin + L"\\" + kExe + L"\""); RegCloseKey(k); logf(L"autostart set"); }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
      setStr(k, L"DisplayName", kName); setStr(k, L"DisplayVersion", kVersion); setStr(k, L"Publisher", L"Local build");
      setStr(k, L"InstallLocation", gRoot); setStr(k, L"DisplayIcon", bin + L"\\" + kExe);
      setStr(k, L"UninstallString", L"\"" + gRoot + L"\\uninstall.exe\" /uninstall"); setStr(k, L"QuietUninstallString", L"\"" + gRoot + L"\\uninstall.exe\" /uninstall /quiet");
      setDword(k, L"NoModify", 1); setDword(k, L"NoRepair", 1); setDword(k, L"EstimatedSize", 1200); RegCloseKey(k); logf(L"uninstall entry added");
    }
    bool started = launchUnelevated(bin + L"\\" + kExe, bin); logf(started ? L"app started" : L"could not start the app now; it starts at the next sign-in");
    if (gLog) fclose(gLog);
    box(started ? L"Steamless Controller is installed. Its icon is in the notification area." : L"Steamless Controller is installed. It starts at your next sign-in.", MB_OK | MB_ICONINFORMATION);
    return 0;
  }
  if (gLog) fclose(gLog);
  box((L"Setup did not finish:\n" + gErr + L"\n\nDetails: " + gRoot + L"\\setup.log").c_str(), MB_OK | MB_ICONERROR);
  return 2;
}

static int uninstall() {
  if (box(L"Remove Steamless Controller and its controller driver?", MB_YESNO | MB_ICONQUESTION) != IDYES) return 1;
  wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); gLog = _wfopen((std::wstring(tmp) + L"steamless-uninstall.log").c_str(), L"w, ccs=UTF-8");
  stopBridge(); removeDriver(); removeCerts();
  HKEY k; if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, kName); RegDeleteValueW(k, kOldName); RegCloseKey(k); }
  RegDeleteTreeW(HKEY_CURRENT_USER, kUninstKey); RegDeleteTreeW(HKEY_CURRENT_USER, kOldUninstKey); logf(L"registry entries removed");
  // this exe lives in the folder: a hidden cmd removes the folder once we have exited
  wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH);
  if (GetFileAttributesW(gRoot.c_str()) != INVALID_FILE_ATTRIBUTES) {
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi; std::wstring cmd = L"cmd.exe /d /c ping -n 3 127.0.0.1 >nul & rmdir /s /q \"" + gRoot + L"\"";
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, win, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); logf(L"folder removal scheduled"); }
  }
  if (gLog) fclose(gLog);
  box(L"Steamless Controller was removed.", MB_OK | MB_ICONINFORMATION);
  return 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int) {
  std::wstring c = cmd ? cmd : L""; gQuiet = c.find(L"/quiet") != std::wstring::npos;
  gRoot = userPrograms(); if (gRoot.empty()) { box(L"Cannot find your Programs folder.", MB_OK | MB_ICONERROR); return 3; }
  gRoot += L"\\"; gRoot += kName;
  return c.find(L"/uninstall") != std::wstring::npos ? uninstall() : install();
}
