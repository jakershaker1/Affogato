#include "wiimote_emu.h"

#include "config.h"
#include "usb_input.h"

#include <coreinit/time.h>
#include <padscore/kpad.h>
#include <padscore/wpad.h>
#include <wups/function_patching.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// Forward-declare real_WPADProbe so GetVirtualChannel() can query free slots
// before the WUPS_MUST_REPLACE_FOR_PROCESS declaration below.
extern WPADError (*real_WPADProbe)(WPADChan channel, WPADExtensionType *outExtensionType) __attribute__((section(".data")));

namespace {

constexpr int MAX_WPAD_CHANS = 4;

bool                gEmuActive                   = false;
int                 gVirtualChan                 = -1;
bool                gVirtualConnected            = false;

WPADDataFormat      gChannelFormat[MAX_WPAD_CHANS] = {
        WPAD_FMT_CORE_ACC_DPD,
        WPAD_FMT_CORE_ACC_DPD,
        WPAD_FMT_CORE_ACC_DPD,
        WPAD_FMT_CORE_ACC_DPD,
};
WPADDpdFormat       gChannelDpdFormat[MAX_WPAD_CHANS] = {
        WPAD_DPD_FMT_BASIC,
        WPAD_DPD_FMT_BASIC,
        WPAD_DPD_FMT_BASIC,
        WPAD_DPD_FMT_BASIC,
};

KPADConnectCallback gKpadConnectCb[MAX_WPAD_CHANS] = {};
WPADConnectCallback gWpadConnectCb[MAX_WPAD_CHANS] = {};

float               gPosX                        = 0.0f;
float               gPosY                        = 0.0f;
float               gPrevPosX                    = 0.0f;
float               gPrevPosY                    = 0.0f;
uint32_t            gPrevHold                    = 0;
uint32_t            gCurrentHold                 = 0;
int8_t              gCurrentPosValid             = 0;
OSTime              gLastPointerActivityTicks    = 0;
OSTime              gWheelUpUntilTicks           = 0;
OSTime              gWheelDownUntilTicks         = 0;

inline bool IsHidKeyDown(const UsbInputSnapshot &snap, uint8_t hidCode) {
    return (snap.keyDownBits[hidCode >> 5] & (1u << (hidCode & 31u))) != 0u;
}

inline float ClampFloat(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

void NotifyDisconnect(int ch) {
    if (ch < 0 || ch >= MAX_WPAD_CHANS || !gVirtualConnected) {
        return;
    }
    gVirtualConnected = false;
    const auto kCb    = gKpadConnectCb[ch];
    const auto wCb    = gWpadConnectCb[ch];
    if (kCb) {
        kCb(static_cast<WPADChan>(ch), WPAD_ERROR_NO_CONTROLLER);
    }
    if (wCb) {
        wCb(static_cast<WPADChan>(ch), WPAD_ERROR_NO_CONTROLLER);
    }
}

void EnsureConnectNotified(int ch) {
    if (ch < 0 || ch >= MAX_WPAD_CHANS || gVirtualConnected) {
        return;
    }
    gVirtualConnected = true;
    const auto kCb    = gKpadConnectCb[ch];
    const auto wCb    = gWpadConnectCb[ch];
    if (kCb) {
        kCb(static_cast<WPADChan>(ch), WPAD_ERROR_NONE);
    }
    if (wCb) {
        wCb(static_cast<WPADChan>(ch), WPAD_ERROR_NONE);
    }
}

int GetVirtualChannel() {
    if (!gEmuActive || !UsbInput_HasDevice()) {
        if (gVirtualConnected) {
            NotifyDisconnect(gVirtualChan);
        }
        gVirtualChan = -1;
        return -1;
    }

    const PluginConfig &cfg         = Config_Get();
    int                 desiredChan = -1;

    if (cfg.channelMode >= 1 && cfg.channelMode <= MAX_WPAD_CHANS) {
        desiredChan = cfg.channelMode - 1;
    } else {
        // Auto mode: stick to current virtual channel unless a real controller claimed it.
        if (gVirtualChan >= 0 && gVirtualChan < MAX_WPAD_CHANS) {
            WPADExtensionType ext = WPAD_EXT_DEV_NOT_FOUND;
            if (real_WPADProbe &&
                real_WPADProbe(static_cast<WPADChan>(gVirtualChan), &ext) == WPAD_ERROR_NO_CONTROLLER) {
                desiredChan = gVirtualChan;
            }
        }
        if (desiredChan < 0) {
            for (int ch = 0; ch < MAX_WPAD_CHANS; ++ch) {
                WPADExtensionType ext = WPAD_EXT_DEV_NOT_FOUND;
                if (!real_WPADProbe ||
                    real_WPADProbe(static_cast<WPADChan>(ch), &ext) == WPAD_ERROR_NO_CONTROLLER) {
                    desiredChan = ch;
                    break;
                }
            }
        }
    }

    if (desiredChan != gVirtualChan) {
        if (gVirtualConnected) {
            NotifyDisconnect(gVirtualChan);
        }
        gVirtualChan = desiredChan;
        gPrevHold    = 0;
    }

    return gVirtualChan;
}

void UpdateVirtualState(const PluginConfig &cfg) {
    UsbInputSnapshot snap{};
    UsbInput_Poll(snap);

    const OSTime now = OSGetSystemTime();

    if (snap.dx != 0 || snap.dy != 0) {
        const float stepX = static_cast<float>(cfg.mouseSensitivity) * 0.0005f;
        const float stepY = stepX * (16.0f / 9.0f);
        gPosX             = ClampFloat(gPosX + static_cast<float>(snap.dx) * stepX, -1.0f, 1.0f);
        gPosY             = ClampFloat(gPosY + static_cast<float>(snap.dy) * stepY, -1.0f, 1.0f);
        gLastPointerActivityTicks = now;
    }

    if (snap.mouseButtons != 0u) {
        gLastPointerActivityTicks = now;
    }

    if (snap.mouseAttached) {
        if (gLastPointerActivityTicks == 0) {
            gLastPointerActivityTicks = now;
        }
        if (cfg.cursorHideSec > 0) {
            const OSTime timeoutTicks = OSSecondsToTicks(static_cast<OSTime>(cfg.cursorHideSec));
            gCurrentPosValid = ((now - gLastPointerActivityTicks) <= timeoutTicks) ? 2 : 0;
        } else {
            gCurrentPosValid = 2;
        }
    } else {
        gCurrentPosValid = 0;
    }

    if (snap.wheel > 0) {
        gWheelUpUntilTicks = now + OSMillisecondsToTicks(50);
    } else if (snap.wheel < 0) {
        gWheelDownUntilTicks = now + OSMillisecondsToTicks(50);
    }

    uint32_t hold = 0;

    // Mouse buttons (HID Boot Protocol bitmask)
    const bool leftClick  = (snap.mouseButtons & 0x01u) != 0u;
    const bool rightClick = (snap.mouseButtons & 0x02u) != 0u;
    if (cfg.swapMouseButtons) {
        if (leftClick) {
            hold |= WPAD_BUTTON_B;
        }
        if (rightClick) {
            hold |= WPAD_BUTTON_A;
        }
    } else {
        if (leftClick) {
            hold |= WPAD_BUTTON_A;
        }
        if (rightClick) {
            hold |= WPAD_BUTTON_B;
        }
    }
    if (snap.mouseButtons & 0x04u) {
        hold |= WPAD_BUTTON_HOME;
    }
    if (snap.mouseButtons & 0x08u) {
        hold |= WPAD_BUTTON_MINUS;
    }
    if (snap.mouseButtons & 0x10u) {
        hold |= WPAD_BUTTON_PLUS;
    }

    // Mouse wheel pulse
    if (gWheelUpUntilTicks > now) {
        hold |= (cfg.scrollMode == 1) ? WPAD_BUTTON_MINUS : WPAD_BUTTON_UP;
    }
    if (gWheelDownUntilTicks > now) {
        hold |= (cfg.scrollMode == 1) ? WPAD_BUTTON_PLUS : WPAD_BUTTON_DOWN;
    }

    // Keyboard: D-Pad (Arrow keys + WASD)
    if (IsHidKeyDown(snap, 0x52) || IsHidKeyDown(snap, 0x1A)) { // Up / W
        hold |= WPAD_BUTTON_UP;
    }
    if (IsHidKeyDown(snap, 0x51) || IsHidKeyDown(snap, 0x16)) { // Down / S
        hold |= WPAD_BUTTON_DOWN;
    }
    if (IsHidKeyDown(snap, 0x50) || IsHidKeyDown(snap, 0x04)) { // Left / A
        hold |= WPAD_BUTTON_LEFT;
    }
    if (IsHidKeyDown(snap, 0x4F) || IsHidKeyDown(snap, 0x07)) { // Right / D
        hold |= WPAD_BUTTON_RIGHT;
    }

    // A / Confirm: Enter, Numpad Enter, Space
    if (IsHidKeyDown(snap, 0x28) || IsHidKeyDown(snap, 0x58) || IsHidKeyDown(snap, 0x2C)) {
        hold |= WPAD_BUTTON_A;
    }
    // B / Back: Backspace, Escape
    if (IsHidKeyDown(snap, 0x2A) || IsHidKeyDown(snap, 0x29)) {
        hold |= WPAD_BUTTON_B;
    }
    // HOME: Home key, Left/Right GUI (Win), F1
    if (IsHidKeyDown(snap, 0x4A) || IsHidKeyDown(snap, 0xE3) ||
        IsHidKeyDown(snap, 0xE7) || IsHidKeyDown(snap, 0x3A)) {
        hold |= WPAD_BUTTON_HOME;
    }
    // + / Next Page: =/+, Numpad +, Page Down, E
    if (IsHidKeyDown(snap, 0x2E) || IsHidKeyDown(snap, 0x57) ||
        IsHidKeyDown(snap, 0x4E) || IsHidKeyDown(snap, 0x08)) {
        hold |= WPAD_BUTTON_PLUS;
    }
    // - / Prev Page: -/_, Numpad -, Page Up, Q
    if (IsHidKeyDown(snap, 0x2D) || IsHidKeyDown(snap, 0x56) ||
        IsHidKeyDown(snap, 0x4B) || IsHidKeyDown(snap, 0x14)) {
        hold |= WPAD_BUTTON_MINUS;
    }
    // 1 / 2 buttons
    if (IsHidKeyDown(snap, 0x1E) || IsHidKeyDown(snap, 0x59)) {
        hold |= WPAD_BUTTON_1;
    }
    if (IsHidKeyDown(snap, 0x1F) || IsHidKeyDown(snap, 0x5A)) {
        hold |= WPAD_BUTTON_2;
    }

    gCurrentHold = hold;
}

uint32_t FillVirtualKpadStatus(int ch, KPADStatus *data, uint32_t size, KPADError *error) {
    if (!data || size == 0) {
        if (error) {
            *error = KPAD_ERROR_OK;
        }
        return 0;
    }

    EnsureConnectNotified(ch);
    UpdateVirtualState(Config_Get());

    KPADStatus &st = data[0];
    std::memset(&st, 0, sizeof(st));

    st.hold    = gCurrentHold;
    st.trigger = gCurrentHold & ~gPrevHold;
    st.release = ~gCurrentHold & gPrevHold;
    gPrevHold  = gCurrentHold;

    st.acc.x        = 0.0f;
    st.acc.y        = 0.0f;
    st.acc.z        = -1.0f;
    st.accMagnitude = 1.0f;
    st.accVariation = 0.0f;

    st.pos.x            = gPosX;
    st.pos.y            = gPosY;
    st.posDiff.x        = gPosX - gPrevPosX;
    st.posDiff.y        = gPosY - gPrevPosY;
    st.posDiffMagnitude = std::sqrt(st.posDiff.x * st.posDiff.x + st.posDiff.y * st.posDiff.y);
    gPrevPosX           = gPosX;
    gPrevPosY           = gPosY;

    st.angle.x            = 1.0f;
    st.angle.y            = 0.0f;
    st.angleDiff.x        = 0.0f;
    st.angleDiff.y        = 0.0f;
    st.angleDiffMagnitude = 0.0f;

    st.dist              = 2.0f;
    st.distDiff          = 0.0f;
    st.distDiffMagnitude = 0.0f;

    st.down.x = 0.0f;
    st.down.y = -1.0f;

    st.extensionType = WPAD_EXT_CORE;
    st.error         = KPAD_ERROR_OK;
    st.posValid      = gCurrentPosValid;
    st.format        = static_cast<uint8_t>(gChannelFormat[ch]);

    if (error) {
        *error = KPAD_ERROR_OK;
    }
    return 1;
}

void FillVirtualWpadStatus(int ch, WPADStatus *status) {
    if (!status) {
        return;
    }

    EnsureConnectNotified(ch);
    UpdateVirtualState(Config_Get());

    std::memset(status, 0, sizeof(*status));
    status->buttons       = static_cast<uint16_t>(gCurrentHold & 0xFFFFu);
    status->acc.x         = 0;
    status->acc.y         = 0;
    status->acc.z         = -100;
    status->extensionType = WPAD_EXT_CORE;
    status->error         = WPAD_ERROR_NONE;

    for (int i = 0; i < WPAD_MAX_IR_DOTS; ++i) {
        status->ir[i].pos.x  = 1023;
        status->ir[i].pos.y  = 1023;
        status->ir[i].pixels = 0;
        status->ir[i].id     = static_cast<uint8_t>(i);
    }

    if (gCurrentPosValid >= 2) {
        const int16_t camX = static_cast<int16_t>(ClampFloat(512.0f - gPosX * 400.0f, 40.0f, 983.0f));
        const int16_t camY = static_cast<int16_t>(ClampFloat(384.0f + gPosY * 300.0f, 0.0f, 767.0f));

        status->ir[0].pos.x  = static_cast<int16_t>(camX - 40);
        status->ir[0].pos.y  = camY;
        status->ir[0].pixels = 20;
        status->ir[0].id     = 0;

        status->ir[1].pos.x  = static_cast<int16_t>(camX + 40);
        status->ir[1].pos.y  = camY;
        status->ir[1].pixels = 20;
        status->ir[1].id     = 1;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// padscore hooks
// ---------------------------------------------------------------------------

DECL_FUNCTION(WPADError, WPADProbe, WPADChan channel, WPADExtensionType *outExtensionType) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        EnsureConnectNotified(vchan);
        if (outExtensionType) {
            *outExtensionType = WPAD_EXT_CORE;
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADProbe(channel, outExtensionType);
}

DECL_FUNCTION(uint32_t, KPADReadEx, KPADChan chan, KPADStatus *data, uint32_t size, KPADError *error) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(chan) == vchan) {
        return FillVirtualKpadStatus(vchan, data, size, error);
    }
    return real_KPADReadEx(chan, data, size, error);
}

DECL_FUNCTION(uint32_t, KPADRead, KPADChan chan, KPADStatus *data, uint32_t size) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(chan) == vchan) {
        return FillVirtualKpadStatus(vchan, data, size, nullptr);
    }
    return real_KPADRead(chan, data, size);
}

DECL_FUNCTION(void, WPADRead, WPADChan channel, WPADStatus *status) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        FillVirtualWpadStatus(vchan, status);
        return;
    }
    real_WPADRead(channel, status);
}

DECL_FUNCTION(WPADError, WPADSetDataFormat, WPADChan channel, WPADDataFormat format) {
    const int ch = static_cast<int>(channel);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gChannelFormat[ch] = format;
    }
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        return WPAD_ERROR_NONE;
    }
    return real_WPADSetDataFormat(channel, format);
}

DECL_FUNCTION(WPADDataFormat, WPADGetDataFormat, WPADChan channel) {
    const int ch    = static_cast<int>(channel);
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        return gChannelFormat[ch];
    }
    return real_WPADGetDataFormat(channel);
}

DECL_FUNCTION(WPADError, WPADControlDpd, WPADChan channel, WPADDpdFormat mode, WPADCallback callback) {
    const int ch = static_cast<int>(channel);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gChannelDpdFormat[ch] = mode;
    }
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        if (callback) {
            callback(channel, WPAD_ERROR_NONE);
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADControlDpd(channel, mode, callback);
}

DECL_FUNCTION(WPADDpdFormat, WPADGetDpdFormat, WPADChan channel) {
    const int ch    = static_cast<int>(channel);
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        return gChannelDpdFormat[ch];
    }
    return real_WPADGetDpdFormat(channel);
}

DECL_FUNCTION(void, KPADEnableDPD, KPADChan chan) {
    const int ch = static_cast<int>(chan);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gChannelDpdFormat[ch] = WPAD_DPD_FMT_BASIC;
    }
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        return;
    }
    real_KPADEnableDPD(chan);
}

DECL_FUNCTION(void, KPADDisableDPD, KPADChan chan) {
    const int ch = static_cast<int>(chan);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gChannelDpdFormat[ch] = WPAD_DPD_FMT_NONE;
    }
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && ch == vchan) {
        return;
    }
    real_KPADDisableDPD(chan);
}

DECL_FUNCTION(WPADError, WPADGetInfo, WPADChan channel, WPADInfo *outInfo) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        if (outInfo) {
            std::memset(outInfo, 0, sizeof(*outInfo));
            outInfo->irEnabled         = TRUE;
            outInfo->speakerEnabled    = FALSE;
            outInfo->extensionAttached = FALSE;
            outInfo->batteryLow        = FALSE;
            outInfo->batteryLevel      = 4;
            outInfo->led               = static_cast<uint8_t>(1u << vchan);
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADGetInfo(channel, outInfo);
}

DECL_FUNCTION(WPADError, WPADGetInfoAsync, WPADChan channel, WPADInfo *outInfo, WPADCallback callback) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        if (outInfo) {
            std::memset(outInfo, 0, sizeof(*outInfo));
            outInfo->irEnabled         = TRUE;
            outInfo->speakerEnabled    = FALSE;
            outInfo->extensionAttached = FALSE;
            outInfo->batteryLow        = FALSE;
            outInfo->batteryLevel      = 4;
            outInfo->led               = static_cast<uint8_t>(1u << vchan);
        }
        if (callback) {
            callback(channel, WPAD_ERROR_NONE);
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADGetInfoAsync(channel, outInfo, callback);
}

DECL_FUNCTION(uint8_t, WPADGetBatteryLevel, WPADChan channel) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        return 4;
    }
    return real_WPADGetBatteryLevel(channel);
}

DECL_FUNCTION(WPADError, WPADControlLed, WPADChan channel, WPADLed led, WPADCallback callback) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        if (callback) {
            callback(channel, WPAD_ERROR_NONE);
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADControlLed(channel, led, callback);
}

DECL_FUNCTION(void, WPADControlMotor, WPADChan channel, BOOL motorEnabled) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        return;
    }
    real_WPADControlMotor(channel, motorEnabled);
}

DECL_FUNCTION(int32_t, WPADControlSpeaker, WPADChan channel, WPADSpeakerCmd mode, WPADCallback callback) {
    const int vchan = GetVirtualChannel();
    if (vchan >= 0 && static_cast<int>(channel) == vchan) {
        if (callback) {
            callback(channel, WPAD_ERROR_NONE);
        }
        return WPAD_ERROR_NONE;
    }
    return real_WPADControlSpeaker(channel, mode, callback);
}

DECL_FUNCTION(KPADConnectCallback, KPADSetConnectCallback, KPADChan chan, KPADConnectCallback callback) {
    const int ch = static_cast<int>(chan);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gKpadConnectCb[ch] = callback;
    }
    return real_KPADSetConnectCallback(chan, callback);
}

DECL_FUNCTION(WPADConnectCallback, WPADSetConnectCallback, WPADChan channel, WPADCallback callback) {
    const int ch = static_cast<int>(channel);
    if (ch >= 0 && ch < MAX_WPAD_CHANS) {
        gWpadConnectCb[ch] = callback;
    }
    return real_WPADSetConnectCallback(channel, callback);
}

WUPS_MUST_REPLACE_FOR_PROCESS(WPADProbe, WUPS_LOADER_LIBRARY_PADSCORE, WPADProbe, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KPADReadEx, WUPS_LOADER_LIBRARY_PADSCORE, KPADReadEx, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KPADRead, WUPS_LOADER_LIBRARY_PADSCORE, KPADRead, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADRead, WUPS_LOADER_LIBRARY_PADSCORE, WPADRead, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADSetDataFormat, WUPS_LOADER_LIBRARY_PADSCORE, WPADSetDataFormat, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADGetDataFormat, WUPS_LOADER_LIBRARY_PADSCORE, WPADGetDataFormat, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADControlDpd, WUPS_LOADER_LIBRARY_PADSCORE, WPADControlDpd, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADGetDpdFormat, WUPS_LOADER_LIBRARY_PADSCORE, WPADGetDpdFormat, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KPADEnableDPD, WUPS_LOADER_LIBRARY_PADSCORE, KPADEnableDPD, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KPADDisableDPD, WUPS_LOADER_LIBRARY_PADSCORE, KPADDisableDPD, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADGetInfo, WUPS_LOADER_LIBRARY_PADSCORE, WPADGetInfo, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADGetInfoAsync, WUPS_LOADER_LIBRARY_PADSCORE, WPADGetInfoAsync, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADGetBatteryLevel, WUPS_LOADER_LIBRARY_PADSCORE, WPADGetBatteryLevel, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADControlLed, WUPS_LOADER_LIBRARY_PADSCORE, WPADControlLed, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADControlMotor, WUPS_LOADER_LIBRARY_PADSCORE, WPADControlMotor, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADControlSpeaker, WUPS_LOADER_LIBRARY_PADSCORE, WPADControlSpeaker, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KPADSetConnectCallback, WUPS_LOADER_LIBRARY_PADSCORE, KPADSetConnectCallback, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(WPADSetConnectCallback, WUPS_LOADER_LIBRARY_PADSCORE, WPADSetConnectCallback, WUPS_FP_TARGET_PROCESS_ALL);

// ---------------------------------------------------------------------------
// Public lifecycle API
// ---------------------------------------------------------------------------

void WiimoteEmu_SetActive(bool active) {
    if (gEmuActive == active) {
        return;
    }
    gEmuActive = active;
    if (!active) {
        NotifyDisconnect(gVirtualChan);
        gVirtualChan              = -1;
        gPrevHold                 = 0;
        gCurrentHold              = 0;
        gCurrentPosValid          = 0;
        gWheelUpUntilTicks        = 0;
        gWheelDownUntilTicks      = 0;
        gLastPointerActivityTicks = 0;
    }
}

void WiimoteEmu_OnAppStart() {
    for (int ch = 0; ch < MAX_WPAD_CHANS; ++ch) {
        gChannelFormat[ch]    = WPAD_FMT_CORE_ACC_DPD;
        gChannelDpdFormat[ch] = WPAD_DPD_FMT_BASIC;
        gKpadConnectCb[ch]    = nullptr;
        gWpadConnectCb[ch]    = nullptr;
    }
    gVirtualChan              = -1;
    gVirtualConnected         = false;
    gPosX                     = 0.0f;
    gPosY                     = 0.0f;
    gPrevPosX                 = 0.0f;
    gPrevPosY                 = 0.0f;
    gPrevHold                 = 0;
    gCurrentHold              = 0;
    gCurrentPosValid          = 0;
    gLastPointerActivityTicks = 0;
    gWheelUpUntilTicks        = 0;
    gWheelDownUntilTicks      = 0;
}

void WiimoteEmu_OnAppEnd() {
    WiimoteEmu_SetActive(false);
    for (int ch = 0; ch < MAX_WPAD_CHANS; ++ch) {
        gKpadConnectCb[ch] = nullptr;
        gWpadConnectCb[ch] = nullptr;
    }
}

void WiimoteEmu_ResetButtons() {
    gPrevHold            = 0;
    gCurrentHold         = 0;
    gWheelUpUntilTicks   = 0;
    gWheelDownUntilTicks = 0;
}
