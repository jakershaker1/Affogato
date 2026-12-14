#pragma once

#include <cstdint>

struct UsbInputSnapshot {
    int32_t  dx;
    int32_t  dy;
    int32_t  wheel;
    uint32_t mouseButtons;
    uint32_t keyDownBits[8]; // 256-bit HID usage ID bitset
    bool     mouseAttached;
    bool     kbdAttached;
};

void UsbInput_Start();
void UsbInput_Stop();
void UsbInput_OnAppEnd();
void UsbInput_ResetTransientState();
bool UsbInput_HasDevice();
void UsbInput_Poll(UsbInputSnapshot &out);

// Live binding capture & config-menu support
void UsbInput_EnterConfigMenu();
void UsbInput_ExitConfigMenu();
void UsbInput_SetCaptureMode(bool enabled);
bool UsbInput_IsCaptureMode();
bool UsbInput_InPostCaptureQuietWindow();
bool UsbInput_TryCaptureNext(uint16_t &outBinding);
