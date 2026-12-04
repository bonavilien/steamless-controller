// Private control channel between the bridge and its driver.
#pragma once
#include <windows.h>
#include <winioctl.h>
// {6B2E7A54-0C0B-4B0E-9E0D-5C0F7B1D3A61}
static const GUID SCB_CONTROL_GUID = {0x6b2e7a54, 0x0c0b, 0x4b0e, {0x9e, 0x0d, 0x5c, 0x0f, 0x7b, 0x1d, 0x3a, 0x61}};
#define SCB_CONTROL_REF L"ctl"
#pragma pack(push, 1)
typedef struct { USHORT Buttons; UCHAR LeftTrigger, RightTrigger; SHORT LX, LY, RX, RY; } SCB_PAD;  // 12 bytes, XINPUT_GAMEPAD layout
typedef struct { UCHAR Large, Small; } SCB_RUMBLE;
#pragma pack(pop)
#define IOCTL_SCB_SET_PAD     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_WRITE_DATA)  // in: SCB_PAD
#define IOCTL_SCB_WAIT_RUMBLE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_DATA)   // out: SCB_RUMBLE, pends until it changes
