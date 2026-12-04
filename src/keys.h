// Keyboard keys for layout.ini ("key:<name>"), shared by the app (sends them) and the settings window (lists and
// records them). Names: A-Z, 0-9, F1-F24, NUMPAD_0-9, the table below, or 0x<vk> for any other key (as recorded).
#pragma once
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace keys {

struct Key { const char* name; UINT vk; const wchar_t* label; };
inline const Key kKeys[] = {
  {"CTRL", VK_CONTROL, L"Ctrl"}, {"SHIFT", VK_SHIFT, L"Shift"}, {"ALT", VK_MENU, L"Alt"}, {"WIN", VK_LWIN, L"Windows"},
  {"ESCAPE", VK_ESCAPE, L"Escape"}, {"TAB", VK_TAB, L"Tab"}, {"SPACE", VK_SPACE, L"Space"}, {"ENTER", VK_RETURN, L"Enter"}, {"BACKSPACE", VK_BACK, L"Backspace"},
  {"UP_ARROW", VK_UP, L"Up arrow"}, {"DOWN_ARROW", VK_DOWN, L"Down arrow"}, {"LEFT_ARROW", VK_LEFT, L"Left arrow"}, {"RIGHT_ARROW", VK_RIGHT, L"Right arrow"},
  {"INSERT", VK_INSERT, L"Insert"}, {"DELETE", VK_DELETE, L"Delete"}, {"HOME", VK_HOME, L"Home"}, {"END", VK_END, L"End"},
  {"PAGE_UP", VK_PRIOR, L"Page Up"}, {"PAGE_DOWN", VK_NEXT, L"Page Down"},
  {"CAPS_LOCK", VK_CAPITAL, L"Caps Lock"}, {"PRINT_SCREEN", VK_SNAPSHOT, L"Print Screen"}, {"PAUSE", VK_PAUSE, L"Pause"}, {"MENU_KEY", VK_APPS, L"Menu key"},
  {"VOLUME_UP", VK_VOLUME_UP, L"Volume up"}, {"VOLUME_DOWN", VK_VOLUME_DOWN, L"Volume down"}, {"MUTE", VK_VOLUME_MUTE, L"Mute"},
  {"PLAY_PAUSE", VK_MEDIA_PLAY_PAUSE, L"Play / Pause"}, {"NEXT_TRACK", VK_MEDIA_NEXT_TRACK, L"Next track"}, {"PREV_TRACK", VK_MEDIA_PREV_TRACK, L"Previous track"},
};

// name (upper case, without "key:") -> virtual key, 0 if unknown
inline UINT vkOf(const std::string& n) {
  if (n.size() == 1 && ((n[0] >= 'A' && n[0] <= 'Z') || (n[0] >= '0' && n[0] <= '9'))) return (UINT)n[0];
  if (n.size() >= 2 && n[0] == 'F' && n.find_first_not_of("0123456789", 1) == std::string::npos) { int f = atoi(n.c_str() + 1); if (f >= 1 && f <= 24) return VK_F1 + f - 1; }
  if (n.size() == 8 && n.rfind("NUMPAD_", 0) == 0 && n[7] >= '0' && n[7] <= '9') return VK_NUMPAD0 + (n[7] - '0');
  if (n.size() > 2 && n[0] == '0' && n[1] == 'X') { UINT v = (UINT)strtoul(n.c_str() + 2, nullptr, 16); return v > 0 && v < 256 ? v : 0; }
  if (n == "LEFT_CTRL" || n == "RIGHT_CTRL") return VK_CONTROL;
  if (n == "LEFT_SHIFT" || n == "RIGHT_SHIFT") return VK_SHIFT;
  if (n == "LEFT_ALT" || n == "RIGHT_ALT") return VK_MENU;
  for (auto& k : kKeys) if (n == k.name) return k.vk;
  return 0;
}
inline UINT normalize(UINT vk) {  // the left / right variants a recording can give
  switch (vk) { case VK_LCONTROL: case VK_RCONTROL: return VK_CONTROL; case VK_LSHIFT: case VK_RSHIFT: return VK_SHIFT;
    case VK_LMENU: case VK_RMENU: return VK_MENU; case VK_RWIN: return VK_LWIN; default: return vk; }
}
inline std::string nameOf(UINT vk) {
  vk = normalize(vk);
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, (char)vk);
  if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "NUMPAD_" + std::to_string(vk - VK_NUMPAD0);
  for (auto& k : kKeys) if (k.vk == vk) return k.name;
  char b[8]; snprintf(b, sizeof b, "0x%02X", vk); return b;
}
inline bool extended(UINT vk) {
  switch (vk) { case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
    case VK_LWIN: case VK_RWIN: case VK_APPS: case VK_DIVIDE: case VK_SNAPSHOT: case VK_RCONTROL: case VK_RMENU: case VK_NUMLOCK: return true; default: return false; }
}
// Label in the user's own keyboard layout for keys that differ between layouts (punctuation)
inline std::wstring labelOf(UINT vk) {
  vk = normalize(vk);
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, (wchar_t)vk);
  if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Numpad " + std::to_wstring(vk - VK_NUMPAD0);
  for (auto& k : kKeys) if (k.vk == vk) return k.label;
  UINT ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7FFF;
  if (ch > 32) return std::wstring(1, (wchar_t)towupper((wchar_t)ch));
  wchar_t b[64] = {}; LONG sc = (LONG)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16; if (extended(vk)) sc |= 1 << 24;
  if (sc && GetKeyNameTextW(sc, b, 64) > 0) return b;
  return std::wstring(L"Key ") + std::to_wstring(vk);
}
// A key event that games reading scan codes (raw input, DirectInput) see too
inline INPUT input(UINT vk, bool up) {
  INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = (WORD)vk; in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
  in.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (extended(vk) ? KEYEVENTF_EXTENDEDKEY : 0); return in;
}

}  // namespace keys
