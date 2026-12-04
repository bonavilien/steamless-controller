// Minimal UMDF2 XInput pad. The pad exists (XUSB interface enabled) only while the bridge holds the control handle;
// when that handle closes for any reason, inputs go neutral and the interface is withdrawn.
// XUSB request codes, reply templates and the 29-byte state layout follow HIDMaestro driver/companion.c and
// profiles/models/xusb-companion.json (MIT, commit 1d3ff38). See THIRD_PARTY.md.
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <wdf.h>
#include "scb_ioctl.h"

static const GUID XUSB_GUID = {0xEC87F1E3, 0xC13B, 0x4100, {0xB5, 0xF7, 0x8B, 0x84, 0xD5, 0x42, 0x60, 0xCB}};
#define XUSB_GET_INFORMATION    0x80006000
#define XUSB_GET_CAPABILITIES   0x8000E004
#define XUSB_GET_LED_STATE      0x8000E008
#define XUSB_GET_STATE          0x8000E00C
#define XUSB_SET_STATE          0x8000A010
#define XUSB_GET_BATTERY_INFO   0x8000E018
#define XUSB_GET_INFORMATION_EX 0x8000E3FC
#define XUSB_WAIT_FOR_INPUT     0x8000E3AC
#define XUSB_POWER_INFO         0x80006380

typedef struct {
  SRWLOCK Lock; WDFFILEOBJECT Owner; SCB_PAD Pad; ULONG Packet;
  SCB_RUMBLE Rumble; ULONG RumbleSeq, RumbleSent; WDFQUEUE InputWaits, RumbleWaits;
} DEVCTX;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVCTX, DevCtx)
typedef struct { BOOLEAN IsControl; BOOLEAN Seen; ULONG LastPacket; } FILECTX;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FILECTX, FileCtx)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD OnDeviceAdd;
EVT_WDF_DEVICE_FILE_CREATE OnCreate;
EVT_WDF_FILE_CLEANUP OnCleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL OnIoctl;
EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT OnSelfManagedIoInit;

static void Reply(WDFREQUEST r, const void* d, size_t n) {
  PVOID o;
  if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(r, n, &o, NULL))) { WdfRequestComplete(r, STATUS_BUFFER_TOO_SMALL); return; }
  RtlCopyMemory(o, d, n);
  WdfRequestCompleteWithInformation(r, STATUS_SUCCESS, n);
}
static void BuildState(const DEVCTX* c, UCHAR s[29]) {
  RtlZeroMemory(s, 29);
  s[0] = 0x03; s[1] = 0x01; s[2] = 1; s[4] = 0xFF;
  RtlCopyMemory(s + 5, &c->Packet, 4);
  s[10] = 0x14;
  RtlCopyMemory(s + 11, &c->Pad, sizeof c->Pad);
}
// Completes every parked WAIT_FOR_INPUT with the current state. Lock held.
static void FlushInputWaits(DEVCTX* c) {
  WDFREQUEST r; UCHAR s[29];
  BuildState(c, s);
  while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(c->InputWaits, &r))) {
    WDFFILEOBJECT f = WdfRequestGetFileObject(r);
    if (f) { FileCtx(f)->Seen = TRUE; FileCtx(f)->LastPacket = c->Packet; }
    Reply(r, s, sizeof s);
  }
}
static void FlushRumbleWait(DEVCTX* c) {
  WDFREQUEST r;
  if (c->RumbleSeq != c->RumbleSent && NT_SUCCESS(WdfIoQueueRetrieveNextRequest(c->RumbleWaits, &r))) {
    c->RumbleSent = c->RumbleSeq;
    Reply(r, &c->Rumble, sizeof c->Rumble);
  }
}
static void SetPad(DEVCTX* c, const SCB_PAD* p) {
  if (RtlEqualMemory(&c->Pad, p, sizeof *p)) return;
  c->Pad = *p; c->Packet++;
  FlushInputWaits(c);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT d, PUNICODE_STRING reg) {
  WDF_DRIVER_CONFIG cfg;
  WDF_DRIVER_CONFIG_INIT(&cfg, OnDeviceAdd);
  return WdfDriverCreate(d, reg, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}

NTSTATUS OnDeviceAdd(WDFDRIVER drv, PWDFDEVICE_INIT init) {
  WDF_FILEOBJECT_CONFIG fc; WDF_OBJECT_ATTRIBUTES a; WDFDEVICE dev; WDF_IO_QUEUE_CONFIG q; NTSTATUS st; UNICODE_STRING ref; DEVCTX* c;
  UNREFERENCED_PARAMETER(drv);
  {
    WDF_PNPPOWER_EVENT_CALLBACKS pp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pp);
    pp.EvtDeviceSelfManagedIoInit = OnSelfManagedIoInit;  // the framework enables interfaces at start; withdraw the pad after that
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pp);
  }
  WDF_FILEOBJECT_CONFIG_INIT(&fc, OnCreate, WDF_NO_EVENT_CALLBACK, OnCleanup);
  WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&a, FILECTX);
  WdfDeviceInitSetFileObjectConfig(init, &fc, &a);
  WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&a, DEVCTX);
  st = WdfDeviceCreate(&init, &a, &dev);
  if (!NT_SUCCESS(st)) return st;
  c = DevCtx(dev);
  InitializeSRWLock(&c->Lock);
  WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&q, WdfIoQueueDispatchParallel);
  q.EvtIoDeviceControl = OnIoctl;
  st = WdfIoQueueCreate(dev, &q, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
  if (!NT_SUCCESS(st)) return st;
  WDF_IO_QUEUE_CONFIG_INIT(&q, WdfIoQueueDispatchManual);
  st = WdfIoQueueCreate(dev, &q, WDF_NO_OBJECT_ATTRIBUTES, &c->InputWaits);
  if (!NT_SUCCESS(st)) return st;
  WDF_IO_QUEUE_CONFIG_INIT(&q, WdfIoQueueDispatchManual);
  st = WdfIoQueueCreate(dev, &q, WDF_NO_OBJECT_ATTRIBUTES, &c->RumbleWaits);
  if (!NT_SUCCESS(st)) return st;
  RtlInitUnicodeString(&ref, SCB_CONTROL_REF);
  st = WdfDeviceCreateDeviceInterface(dev, &SCB_CONTROL_GUID, &ref);
  if (!NT_SUCCESS(st)) return st;
  st = WdfDeviceCreateDeviceInterface(dev, &XUSB_GUID, NULL);
  if (!NT_SUCCESS(st)) return st;
  WdfDeviceSetDeviceInterfaceState(dev, &XUSB_GUID, NULL, FALSE);  // no pad until the bridge attaches
  return STATUS_SUCCESS;
}

NTSTATUS OnSelfManagedIoInit(WDFDEVICE dev) {
  DEVCTX* c = DevCtx(dev); BOOLEAN owned;
  AcquireSRWLockShared(&c->Lock); owned = c->Owner != NULL; ReleaseSRWLockShared(&c->Lock);
  if (!owned) WdfDeviceSetDeviceInterfaceState(dev, &XUSB_GUID, NULL, FALSE);
  return STATUS_SUCCESS;
}

VOID OnCreate(WDFDEVICE dev, WDFREQUEST req, WDFFILEOBJECT f) {
  DEVCTX* c = DevCtx(dev); PUNICODE_STRING n = WdfFileObjectGetFileName(f); BOOLEAN ctl; NTSTATUS st = STATUS_SUCCESS; UNICODE_STRING want;
  RtlInitUnicodeString(&want, L"\\" SCB_CONTROL_REF);
  ctl = n && n->Length == want.Length && RtlEqualMemory(n->Buffer, want.Buffer, want.Length);
  if (ctl) {
    AcquireSRWLockExclusive(&c->Lock);
    if (c->Owner) st = STATUS_SHARING_VIOLATION;
    else {
      c->Owner = f; RtlZeroMemory(&c->Pad, sizeof c->Pad); c->Packet++;
      RtlZeroMemory(&c->Rumble, sizeof c->Rumble); c->RumbleSent = c->RumbleSeq;
    }
    ReleaseSRWLockExclusive(&c->Lock);
    if (NT_SUCCESS(st)) { FileCtx(f)->IsControl = TRUE; WdfDeviceSetDeviceInterfaceState(dev, &XUSB_GUID, NULL, TRUE); }
  }
  WdfRequestComplete(req, st);
}

VOID OnCleanup(WDFFILEOBJECT f) {
  WDFDEVICE dev = WdfFileObjectGetDevice(f); DEVCTX* c = DevCtx(dev); SCB_PAD z; BOOLEAN was = FALSE;
  if (!FileCtx(f)->IsControl) return;
  RtlZeroMemory(&z, sizeof z);
  AcquireSRWLockExclusive(&c->Lock);
  if (c->Owner == f) { c->Owner = NULL; was = TRUE; SetPad(c, &z); }
  ReleaseSRWLockExclusive(&c->Lock);
  if (was) WdfDeviceSetDeviceInterfaceState(dev, &XUSB_GUID, NULL, FALSE);
}

VOID OnIoctl(WDFQUEUE q, WDFREQUEST r, size_t outLen, size_t inLen, ULONG code) {
  WDFDEVICE dev = WdfIoQueueGetDevice(q); DEVCTX* c = DevCtx(dev); WDFFILEOBJECT f = WdfRequestGetFileObject(r);
  BOOLEAN ctl = f && FileCtx(f)->IsControl; PUCHAR in; UCHAR s[29]; NTSTATUS st; BOOLEAN owned;
  // 0.1.2: interface withdrawal alone did not hide the pad from XInput (0.1.0 and 0.1.1 on BONAVITOP), so while no bridge is
  // attached every XUSB request is answered "device not connected".
  if (!ctl && code != IOCTL_SCB_SET_PAD && code != IOCTL_SCB_WAIT_RUMBLE) {
    AcquireSRWLockShared(&c->Lock); owned = c->Owner != NULL; ReleaseSRWLockShared(&c->Lock);
    if (!owned) { WdfRequestComplete(r, STATUS_DEVICE_NOT_CONNECTED); return; }
  }
  switch (code) {
  case IOCTL_SCB_SET_PAD:
    if (!ctl) { WdfRequestComplete(r, STATUS_ACCESS_DENIED); return; }
    st = WdfRequestRetrieveInputBuffer(r, sizeof(SCB_PAD), (PVOID*)&in, NULL);
    if (NT_SUCCESS(st)) {
      SCB_PAD p; RtlCopyMemory(&p, in, sizeof p);
      AcquireSRWLockExclusive(&c->Lock); SetPad(c, &p); ReleaseSRWLockExclusive(&c->Lock);
    }
    WdfRequestComplete(r, st); return;
  case IOCTL_SCB_WAIT_RUMBLE:
    if (!ctl) { WdfRequestComplete(r, STATUS_ACCESS_DENIED); return; }
    if (outLen < sizeof(SCB_RUMBLE)) { WdfRequestComplete(r, STATUS_BUFFER_TOO_SMALL); return; }
    st = WdfRequestForwardToIoQueue(r, c->RumbleWaits);
    if (!NT_SUCCESS(st)) { WdfRequestComplete(r, st); return; }
    AcquireSRWLockExclusive(&c->Lock); FlushRumbleWait(c); ReleaseSRWLockExclusive(&c->Lock);
    return;
  case XUSB_GET_INFORMATION: {
    static const UCHAR b[12] = {3, 1, 1, 0, 0, 0, 0, 0, 0x5E, 0x04, 0x8E, 0x02};
    Reply(r, b, sizeof b); return; }
  case XUSB_GET_INFORMATION_EX: {
    UCHAR b[64] = {3, 1, 1, 1}; b[8] = 0x5E; b[9] = 0x04; b[10] = 0x8E; b[11] = 0x02;
    Reply(r, b, outLen < 64 ? outLen : 64); return; }
  case XUSB_GET_CAPABILITIES:
    if (outLen >= 36) {
      static const UCHAR b[36] = {3, 1, 1, 1, 0x0C, 0, 0x5E, 0x04, 0x8E, 0x02, 0x10, 0x01, 0x00, 0xFA, 0x34, 0x22, 0xFF, 0xF7,
        0xFF, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF};
      Reply(r, b, sizeof b);
    } else {
      static const UCHAR b[24] = {3, 1, 0, 1, 0xFF, 0xF7, 0xFF, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF};
      Reply(r, b, sizeof b);
    }
    return;
  case XUSB_GET_LED_STATE: { static const UCHAR b[3] = {0, 0, 6}; Reply(r, b, sizeof b); return; }
  case XUSB_GET_BATTERY_INFO: { static const UCHAR b[4] = {0, 0, 1, 3}; Reply(r, b, sizeof b); return; }  // wired, full
  case XUSB_POWER_INFO: WdfRequestComplete(r, STATUS_SUCCESS); return;
  case XUSB_GET_STATE:
    AcquireSRWLockExclusive(&c->Lock);
    BuildState(c, s);
    if (f) { FileCtx(f)->Seen = TRUE; FileCtx(f)->LastPacket = c->Packet; }
    ReleaseSRWLockExclusive(&c->Lock);
    Reply(r, s, sizeof s); return;
  case XUSB_SET_STATE:  // index, led, large motor, small motor, command (bit 1 = rumble); layout unverified here
    if (inLen >= 5 && NT_SUCCESS(WdfRequestRetrieveInputBuffer(r, 5, (PVOID*)&in, NULL)) && (in[4] & 2)) {
      AcquireSRWLockExclusive(&c->Lock);
      if (c->Rumble.Large != in[2] || c->Rumble.Small != in[3]) { c->Rumble.Large = in[2]; c->Rumble.Small = in[3]; c->RumbleSeq++; FlushRumbleWait(c); }
      ReleaseSRWLockExclusive(&c->Lock);
    }
    WdfRequestComplete(r, STATUS_SUCCESS); return;
  case XUSB_WAIT_FOR_INPUT:
    if (inLen < 4 || outLen < 29 || !NT_SUCCESS(WdfRequestRetrieveInputBuffer(r, 4, (PVOID*)&in, NULL)) || in[0] != 2 || in[1] != 1 || in[2] != 0) {
      WdfRequestComplete(r, STATUS_INVALID_PARAMETER); return;
    }
    if (in[3] == 2) { RtlZeroMemory(s, sizeof s); s[0] = 3; s[1] = 1; s[2] = 3; Reply(r, s, sizeof s); return; }
    AcquireSRWLockExclusive(&c->Lock);
    if (f && (!FileCtx(f)->Seen || FileCtx(f)->LastPacket != c->Packet)) {
      BuildState(c, s); FileCtx(f)->Seen = TRUE; FileCtx(f)->LastPacket = c->Packet;
      ReleaseSRWLockExclusive(&c->Lock);
      Reply(r, s, sizeof s); return;
    }
    st = WdfRequestForwardToIoQueue(r, c->InputWaits);
    ReleaseSRWLockExclusive(&c->Lock);
    if (!NT_SUCCESS(st)) WdfRequestComplete(r, st);
    return;
  default: WdfRequestComplete(r, STATUS_INVALID_DEVICE_REQUEST); return;
  }
}
