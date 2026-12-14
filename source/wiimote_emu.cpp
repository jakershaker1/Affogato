#include "wiimote_emu.h"

#include "config.h"
#include "input_binding.h"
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
bool                gPointerWakeByKey            = false;
OSTime              gLastUpdateTicks             = 0;
OSTime              gLastPointerActivityTicks    = 0;
OSTime              gWheelUpUntilTicks           = 0;
OSTime              gWheelDownUntilTicks         = 0;

float               gShakePhase                  = 0.0f;
float               gAccX                        = 0.0f;
float               gAccY                        = 0.0f;
float               gAccZ                        = -1.0f;
float               gAccMagnitude                = 1.0f;
float               gAccVariation                = 0.0f;

inline float ClampFloat(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

bool IsBindingActive(const UsbInputSnapshot &snap, InputBinding bind,
                     bool wheelUpActive, bool wheelDownActive) {
    if (bind == BIND_NONE) {
        return false;
    }
    const uint16_t type = GetBindType(bind);
    const uint8_t  code = GetBindCode(bind);
    if (type == BIND_TYPE_KEY) {
        return (snap.keyDownBits[code >> 5] & (1u << (code & 31u))) != 0u;
    }
    if (type == BIND_TYPE_MOUSE_BTN) {
        return (snap.mouseButtons & (1u << (code & 0x07u))) != 0u;
    }
    if (type == BIND_TYPE_MOUSE_WHEEL) {
        if (code == 0u) {
            return wheelUpActive;
        }
        if (code == 1u) {
            return wheelDownActive;
        }
    }
    return false;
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
    float dt = 1.0f / 60.0f;
    if (gLastUpdateTicks != 0 && now > gLastUpdateTicks) {
        const float rawDt = static_cast<float>(OSTicksToMicroseconds(now - gLastUpdateTicks)) / 1000000.0f;
        dt                = ClampFloat(rawDt, 0.0f, 0.05f);
    }
    gLastUpdateTicks = now;

    if (UsbInput_IsCaptureMode() || UsbInput_InPostCaptureQuietWindow()) {
        gWheelUpUntilTicks   = 0;
        gWheelDownUntilTicks = 0;
        gCurrentHold         = 0;
        gShakePhase          = 0.0f;
        gAccX                = 0.0f;
        gAccY                = 0.0f;
        gAccZ                = -1.0f;
        gAccMagnitude        = 1.0f;
        gAccVariation        = 0.0f;
        return;
    }

    if (snap.wheel > 0) {
        gWheelUpUntilTicks = now + OSMillisecondsToTicks(cfg.wheelPulseMs);
    } else if (snap.wheel < 0) {
        gWheelDownUntilTicks = now + OSMillisecondsToTicks(cfg.wheelPulseMs);
    }

    const bool wheelUpActive   = (gWheelUpUntilTicks > now);
    const bool wheelDownActive = (gWheelDownUntilTicks > now);

    // Mouse pointer movement
    if (cfg.mousePointerEnabled && (snap.dx != 0 || snap.dy != 0)) {
        const float stepX = static_cast<float>(cfg.mouseSensX) * 0.0005f *
                            (cfg.invertMouseX ? -1.0f : 1.0f);
        const float stepY = static_cast<float>(cfg.mouseSensY) * 0.0005f * (16.0f / 9.0f) *
                            (cfg.invertMouseY ? -1.0f : 1.0f);
        gPosX                     = ClampFloat(gPosX + static_cast<float>(snap.dx) * stepX, -1.0f, 1.0f);
        gPosY                     = ClampFloat(gPosY + static_cast<float>(snap.dy) * stepY, -1.0f, 1.0f);
        gLastPointerActivityTicks = now;
        gPointerWakeByKey         = false;
    }

    // Keyboard pointer movement
    const float kx = (IsBindingActive(snap, cfg.ptrRightBind, wheelUpActive, wheelDownActive) ? 1.0f : 0.0f) -
                     (IsBindingActive(snap, cfg.ptrLeftBind, wheelUpActive, wheelDownActive) ? 1.0f : 0.0f);
    const float ky = (IsBindingActive(snap, cfg.ptrDownBind, wheelUpActive, wheelDownActive) ? 1.0f : 0.0f) -
                     (IsBindingActive(snap, cfg.ptrUpBind, wheelUpActive, wheelDownActive) ? 1.0f : 0.0f);
    if (kx != 0.0f || ky != 0.0f) {
        const float speedX        = static_cast<float>(cfg.keyPtrSpeed) * 0.2f * dt;
        const float speedY        = speedX * (16.0f / 9.0f);
        gPosX                     = ClampFloat(gPosX + kx * speedX, -1.0f, 1.0f);
        gPosY                     = ClampFloat(gPosY + ky * speedY, -1.0f, 1.0f);
        gLastPointerActivityTicks = now;
        gPointerWakeByKey         = true;
    }

    // Center cursor hotkey
    if (IsBindingActive(snap, cfg.centerCursorBind, wheelUpActive, wheelDownActive)) {
        gPosX                     = 0.0f;
        gPosY                     = 0.0f;
        gLastPointerActivityTicks = now;
        gPointerWakeByKey         = true;
    }

    if (snap.mouseButtons != 0u) {
        gLastPointerActivityTicks = now;
    }

    const bool hasPointerSource = (cfg.mousePointerEnabled && snap.mouseAttached) || gPointerWakeByKey;
    if (hasPointerSource) {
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

    // Button mappings (primary + secondary + wheel actions)
    uint32_t hold = 0;
    for (int i = 0; i < WIIMOTE_BTN_COUNT; ++i) {
        const auto idx = static_cast<WiimoteButtonIdx>(i);
        if (IsBindingActive(snap, cfg.primaryBind[i], wheelUpActive, wheelDownActive) ||
            IsBindingActive(snap, cfg.secondaryBind[i], wheelUpActive, wheelDownActive)) {
            hold |= WiimoteBtnIdxToWpadBit(idx, cfg.sidewaysDpad);
        }
    }

    if (wheelUpActive) {
        hold |= WiimoteActionToWpadBit(cfg.wheelUpAction, cfg.sidewaysDpad);
    }
    if (wheelDownActive) {
        hold |= WiimoteActionToWpadBit(cfg.wheelDownAction, cfg.sidewaysDpad);
    }

    gCurrentHold = hold;

    // Wiimote shake emulation
    if (IsBindingActive(snap, cfg.shakeBind, wheelUpActive, wheelDownActive)) {
        gShakePhase += dt * 36.0f;
        const float nx = std::sin(gShakePhase) * 2.2f;
        const float ny = std::cos(gShakePhase) * 1.4f;
        const float nz = -1.0f + std::sin(gShakePhase * 1.5f) * 1.6f;
        const float dx = nx - gAccX;
        const float dy = ny - gAccY;
        const float dz = nz - gAccZ;
        gAccX          = nx;
        gAccY          = ny;
        gAccZ          = nz;
        gAccMagnitude  = std::sqrt(nx * nx + ny * ny + nz * nz);
        gAccVariation  = std::sqrt(dx * dx + dy * dy + dz * dz);
    } else {
        gShakePhase   = 0.0f;
        gAccX         = 0.0f;
        gAccY         = 0.0f;
        gAccZ         = -1.0f;
        gAccMagnitude = 1.0f;
        gAccVariation = 0.0f;
    }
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

    st.acc.x        = gAccX;
    st.acc.y        = gAccY;
    st.acc.z        = gAccZ;
    st.accMagnitude = gAccMagnitude;
    st.accVariation = gAccVariation;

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
    status->acc.x         = static_cast<int16_t>(gAccX * 100.0f);
    status->acc.y         = static_cast<int16_t>(gAccY * 100.0f);
    status->acc.z         = static_cast<int16_t>(gAccZ * 100.0f);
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
        gPointerWakeByKey         = false;
        gWheelUpUntilTicks        = 0;
        gWheelDownUntilTicks      = 0;
        gLastUpdateTicks          = 0;
        gLastPointerActivityTicks = 0;
        gShakePhase               = 0.0f;
        gAccX                     = 0.0f;
        gAccY                     = 0.0f;
        gAccZ                     = -1.0f;
        gAccMagnitude             = 1.0f;
        gAccVariation             = 0.0f;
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
    gPointerWakeByKey         = false;
    gLastUpdateTicks          = 0;
    gLastPointerActivityTicks = 0;
    gWheelUpUntilTicks        = 0;
    gWheelDownUntilTicks      = 0;
    gShakePhase               = 0.0f;
    gAccX                     = 0.0f;
    gAccY                     = 0.0f;
    gAccZ                     = -1.0f;
    gAccMagnitude             = 1.0f;
    gAccVariation             = 0.0f;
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
    gShakePhase          = 0.0f;
    gAccX                = 0.0f;
    gAccY                = 0.0f;
    gAccZ                = -1.0f;
    gAccMagnitude        = 1.0f;
    gAccVariation        = 0.0f;
}
