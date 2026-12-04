// Publishes the pad through our driver. The pad exists only while this handle is open, so closing it (or crashing) releases everything.
#pragma once
#include <initguid.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <vector>
#include "driver/scb_ioctl.h"
#include "xpad.h"

struct DriverSink : XSink {
  HANDLE h = INVALID_HANDLE_VALUE;
  bool attach() {
    if (h != INVALID_HANDLE_VALUE) return true;
    GUID g = SCB_CONTROL_GUID; ULONG n = 0;
    if (CM_Get_Device_Interface_List_SizeW(&n, &g, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || n < 2) return false;
    std::vector<wchar_t> b(n);
    if (CM_Get_Device_Interface_ListW(&g, nullptr, b.data(), n, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !b[0]) return false;
    h = CreateFileW(b.data(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    return h != INVALID_HANDLE_VALUE;
  }
  void detach() { if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); h = INVALID_HANDLE_VALUE; } }
  bool send(const XPad& p) override {
    if (!attach()) return false;
    SCB_PAD s{p.buttons, p.lt, p.rt, p.lx, p.ly, p.rx, p.ry}; DWORD n;
    if (DeviceIoControl(h, IOCTL_SCB_SET_PAD, &s, sizeof s, nullptr, 0, &n, nullptr)) return true;
    detach(); return false;
  }
  ~DriverSink() override { detach(); }
};
