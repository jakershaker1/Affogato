#include "usb_input.h"

#include "input_binding.h"

#include <coreinit/time.h>
#include <nsyshid/hid.h>
#include <nsyskbd/nsyskbd.h>
#include <wups/function_patching.h>

#include <cstdint>
#include <cstring>

namespace {

// ---------------------------------------------------------------------------
// Lock-free USB state (updated on CafeOS USB/HID/KBD threads, polled on main)
// ---------------------------------------------------------------------------

constexpr int MAX_USB_MICE = 4;

struct alignas(64) UsbMouseSlot {
    alignas(64) uint8_t readBuf[64];
    uint32_t          handle;
    uint16_t          readLen;
    uint8_t           interfaceIndex;
    uint8_t           subClass;
    uint8_t           protocol;
    volatile uint32_t buttons;
    volatile uint32_t attached;
};

UsbMouseSlot      gMouseSlots[MAX_USB_MICE] = {};
HIDClient         gHidClient                = {};
bool              gHidSetupOk               = false;
bool              gHidClientAdded           = false;

volatile uint32_t gUsbActive                = 0;
volatile int32_t  gMouseAccumDX             = 0;
volatile int32_t  gMouseAccumDY             = 0;
volatile int32_t  gMouseAccumWheel          = 0;
volatile uint32_t gMouseButtonMask          = 0;
volatile int32_t  gMouseAttachedCount       = 0;

volatile uint32_t gKeyDownBits[8]           = {};
volatile uint32_t gKbdChannelMask           = 0;

// Tee callbacks for nsyskbd so apps / swkbd can still receive keyboard events
volatile KDBAttachCallback gAppAttachCb     = nullptr;
volatile KDBAttachCallback gAppDetachCb     = nullptr;
volatile KDBKeyCallback    gAppKeyCb        = nullptr;
volatile uint32_t          gAppOwnsKbd      = 0;
volatile uint32_t          gPluginKbdReady  = 0;

// Live capture state (used inside Aroma Config Menu)
volatile uint32_t          gCaptureMode                 = 0;
volatile int32_t           gCaptureWheelAccum           = 0;
uint32_t                   gCaptureBaseKeys[8]          = {};
uint32_t                   gCaptureBaseMouse            = 0;
OSTime                     gPostCaptureQuietUntilTicks  = 0;

void ClearAllKeys() {
    for (int i = 0; i < 8; ++i) {
        __atomic_store_n(&gKeyDownBits[i], 0u, __ATOMIC_RELEASE);
    }
}

uint32_t RecomputeMouseButtonMask() {
    uint32_t mask = 0;
    for (int i = 0; i < MAX_USB_MICE; ++i) {
        if (__atomic_load_n(&gMouseSlots[i].attached, __ATOMIC_ACQUIRE)) {
            mask |= __atomic_load_n(&gMouseSlots[i].buttons, __ATOMIC_RELAXED);
        }
    }
    return mask;
}

void OnMouseRead(uint32_t handle, int32_t error, uint8_t *buffer,
                 uint32_t bytesTransferred, void *userContext) {
    auto *slot = static_cast<UsbMouseSlot *>(userContext);
    if (!slot) {
        return;
    }
    if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (!__atomic_load_n(&slot->attached, __ATOMIC_ACQUIRE) || slot->handle != handle) {
        return;
    }

    if (error == 0) {
        if (buffer && bytesTransferred >= 3) {
            const uint32_t btns  = static_cast<uint32_t>(buffer[0]);
            const int32_t  dx    = static_cast<int32_t>(static_cast<int8_t>(buffer[1]));
            const int32_t  dy    = static_cast<int32_t>(static_cast<int8_t>(buffer[2]));
            const int32_t  wheel = (bytesTransferred >= 4)
                                           ? static_cast<int32_t>(static_cast<int8_t>(buffer[3]))
                                           : 0;

            __atomic_store_n(&slot->buttons, btns, __ATOMIC_RELAXED);
            __atomic_store_n(&gMouseButtonMask, RecomputeMouseButtonMask(), __ATOMIC_RELEASE);
            if (dx != 0) {
                __atomic_add_fetch(&gMouseAccumDX, dx, __ATOMIC_RELAXED);
            }
            if (dy != 0) {
                __atomic_add_fetch(&gMouseAccumDY, dy, __ATOMIC_RELAXED);
            }
            if (wheel != 0) {
                __atomic_add_fetch(&gMouseAccumWheel, wheel, __ATOMIC_RELAXED);
                if (__atomic_load_n(&gCaptureMode, __ATOMIC_ACQUIRE) != 0u) {
                    __atomic_add_fetch(&gCaptureWheelAccum, wheel, __ATOMIC_RELAXED);
                }
            }
        }
        if (slot->readLen > 0 && __atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
            HIDRead(handle, slot->readBuf, slot->readLen, OnMouseRead, slot);
        }
    }
}

void OnMouseSetProtocol(uint32_t handle, int32_t /*error*/, uint8_t * /*buffer*/,
                        uint32_t /*bytesTransferred*/, void *userContext) {
    auto *slot = static_cast<UsbMouseSlot *>(userContext);
    if (!slot) {
        return;
    }
    if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
        return;
    }
    if (__atomic_load_n(&slot->attached, __ATOMIC_ACQUIRE) && slot->handle == handle &&
        slot->readLen > 0) {
        // Start reading regardless of SetProtocol error: some mice/receivers
        // reject SetProtocol(boot) yet emit standard boot-compatible reports.
        HIDRead(handle, slot->readBuf, slot->readLen, OnMouseRead, slot);
    }
}

int32_t OnHidAttach(HIDClient * /*client*/, HIDDevice *device, HIDAttachEvent attach) {
    if (!device) {
        return HID_DEVICE_DETACH;
    }

    if (attach == HID_DEVICE_ATTACH) {
        if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
            return HID_DEVICE_DETACH;
        }
        // Claim ONLY USB mice (protocol == 2, subClass <= 1); leave keyboards
        // to nsyskbd and other HID devices to their respective handlers.
        if (device->protocol != 2 || device->subClass > 1) {
            return HID_DEVICE_DETACH;
        }

        UsbMouseSlot *slot     = nullptr;
        const uint32_t handle  = device->handle;
        const uint8_t  iface   = device->interfaceIndex;
        const uint8_t  subCls  = device->subClass;
        uint16_t       readLen = device->maxPacketSizeRx;
        if (readLen < 4) {
            readLen = 4;
        }
        if (readLen > 64) {
            readLen = 64;
        }

        for (int i = 0; i < MAX_USB_MICE; ++i) {
            if (!__atomic_load_n(&gMouseSlots[i].attached, __ATOMIC_ACQUIRE)) {
                slot = &gMouseSlots[i];
                std::memset(slot, 0, sizeof(*slot));
                slot->handle         = handle;
                slot->interfaceIndex = iface;
                slot->subClass       = subCls;
                slot->protocol       = device->protocol;
                slot->readLen        = readLen;
                __atomic_store_n(&slot->attached, 1u, __ATOMIC_RELEASE);
                __atomic_add_fetch(&gMouseAttachedCount, 1, __ATOMIC_RELEASE);
                break;
            }
        }

        if (!slot) {
            return HID_DEVICE_DETACH;
        }

        if (subCls == 1) {
            HIDSetProtocol(handle, iface, 0 /* Boot Protocol */, OnMouseSetProtocol, slot);
        } else {
            HIDRead(handle, slot->readBuf, readLen, OnMouseRead, slot);
        }
        return HID_DEVICE_ATTACH;
    } else {
        for (int i = 0; i < MAX_USB_MICE; ++i) {
            if (__atomic_load_n(&gMouseSlots[i].attached, __ATOMIC_ACQUIRE) &&
                gMouseSlots[i].handle == device->handle) {
                __atomic_store_n(&gMouseSlots[i].attached, 0u, __ATOMIC_RELEASE);
                gMouseSlots[i].handle = 0;
                __atomic_store_n(&gMouseSlots[i].buttons, 0u, __ATOMIC_RELAXED);
                if (__atomic_sub_fetch(&gMouseAttachedCount, 1, __ATOMIC_ACQ_REL) < 0) {
                    __atomic_store_n(&gMouseAttachedCount, 0, __ATOMIC_RELEASE);
                }
            }
        }
        __atomic_store_n(&gMouseButtonMask, RecomputeMouseButtonMask(), __ATOMIC_RELEASE);
        return HID_DEVICE_DETACH;
    }
}

void OnKbdAttach(KBDAttachEvent *ev) {
    if (ev) {
        const uint32_t bit = 1u << (ev->channel & 31u);
        __atomic_fetch_or(&gKbdChannelMask, bit, __ATOMIC_RELEASE);
    }
    const auto cb = __atomic_load_n(&gAppAttachCb, __ATOMIC_ACQUIRE);
    if (cb) {
        cb(ev);
    }
}

void OnKbdDetach(KBDAttachEvent *ev) {
    if (ev) {
        const uint32_t bit  = 1u << (ev->channel & 31u);
        const uint32_t prev = __atomic_fetch_and(&gKbdChannelMask, ~bit, __ATOMIC_ACQ_REL);
        if ((prev & ~bit) == 0u) {
            ClearAllKeys();
        }
    }
    const auto cb = __atomic_load_n(&gAppDetachCb, __ATOMIC_ACQUIRE);
    if (cb) {
        cb(ev);
    }
}

void OnKbdKey(KBDKeyEvent *ev) {
    if (ev && __atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
        const uint8_t  code = ev->hidCode;
        const uint32_t word = code >> 5;
        const uint32_t bit  = 1u << (code & 31u);
        if (ev->isPressedDown) {
            __atomic_fetch_or(&gKeyDownBits[word], bit, __ATOMIC_RELEASE);
        } else {
            __atomic_fetch_and(&gKeyDownBits[word], ~bit, __ATOMIC_RELEASE);
        }
    }
    const auto cb = __atomic_load_n(&gAppKeyCb, __ATOMIC_ACQUIRE);
    if (cb) {
        cb(ev);
    }
}

void ReplayAttachedKeyboards(KDBAttachCallback attachCb) {
    if (!attachCb) {
        return;
    }
    const uint32_t mask = __atomic_load_n(&gKbdChannelMask, __ATOMIC_ACQUIRE);
    for (uint32_t ch = 0; ch < 32; ++ch) {
        if (mask & (1u << ch)) {
            KBDAttachEvent ev{};
            ev.channel = static_cast<uint8_t>(ch);
            attachCb(&ev);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// nsyskbd hooks: tee keyboard events when active, pass through when inactive
// ---------------------------------------------------------------------------

DECL_FUNCTION(KDBError, KBDSetup,
              KDBAttachCallback attachCallback,
              KDBAttachCallback detachCallback,
              KDBKeyCallback keyCallback) {
    __atomic_store_n(&gAppAttachCb, attachCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppDetachCb, detachCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppKeyCb, keyCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppOwnsKbd, 1u, __ATOMIC_RELEASE);

    if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE)) {
        return real_KBDSetup(attachCallback, detachCallback, keyCallback);
    }

    if (!__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE)) {
        const KDBError err = real_KBDSetup(OnKbdAttach, OnKbdDetach, OnKbdKey);
        if (err == KDB_ERROR_NONE || err == KDB_ERROR_ALREADY_INITIALIZED) {
            __atomic_store_n(&gPluginKbdReady, 1u, __ATOMIC_RELEASE);
        }
        return err;
    }

    ReplayAttachedKeyboards(attachCallback);
    return KDB_ERROR_NONE;
}

DECL_FUNCTION(KDBError, KBDInit,
              uint32_t unused,
              KDBAttachCallback attachCallback,
              KDBAttachCallback detachCallback,
              KDBKeyCallback keyCallback) {
    __atomic_store_n(&gAppAttachCb, attachCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppDetachCb, detachCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppKeyCb, keyCallback, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppOwnsKbd, 1u, __ATOMIC_RELEASE);

    if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE)) {
        return real_KBDInit(unused, attachCallback, detachCallback, keyCallback);
    }

    if (!__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE)) {
        const KDBError err = real_KBDInit(unused, OnKbdAttach, OnKbdDetach, OnKbdKey);
        if (err == KDB_ERROR_NONE || err == KDB_ERROR_ALREADY_INITIALIZED) {
            __atomic_store_n(&gPluginKbdReady, 1u, __ATOMIC_RELEASE);
        }
        return err;
    }

    ReplayAttachedKeyboards(attachCallback);
    return KDB_ERROR_NONE;
}

DECL_FUNCTION(KDBError, KBDTeardown) {
    __atomic_store_n(&gAppKeyCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppAttachCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppDetachCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppOwnsKbd, 0u, __ATOMIC_RELEASE);

    if (!__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&gPluginKbdReady, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&gKbdChannelMask, 0u, __ATOMIC_RELEASE);
        ClearAllKeys();
        return real_KBDTeardown();
    }

    return KDB_ERROR_NONE;
}

WUPS_MUST_REPLACE_FOR_PROCESS(KBDSetup, WUPS_LOADER_LIBRARY_NSYSKBD, KBDSetup, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KBDInit, WUPS_LOADER_LIBRARY_NSYSKBD, KBDInit, WUPS_FP_TARGET_PROCESS_ALL);
WUPS_MUST_REPLACE_FOR_PROCESS(KBDTeardown, WUPS_LOADER_LIBRARY_NSYSKBD, KBDTeardown, WUPS_FP_TARGET_PROCESS_ALL);

// ---------------------------------------------------------------------------
// Public lifecycle API
// ---------------------------------------------------------------------------

void UsbInput_Start() {
    if (__atomic_exchange_n(&gUsbActive, 1u, __ATOMIC_ACQ_REL) != 0u) {
        return;
    }

    if (!gHidSetupOk) {
        gHidSetupOk = (HIDSetup() >= 0);
    }
    if (gHidSetupOk && !gHidClientAdded) {
        std::memset(&gHidClient, 0, sizeof(gHidClient));
        gHidClientAdded = (HIDAddClient(&gHidClient, OnHidAttach) >= 0);
    }

    if (!__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&gAppOwnsKbd, __ATOMIC_ACQUIRE)) {
        const KDBError err = real_KBDSetup
                                     ? real_KBDSetup(OnKbdAttach, OnKbdDetach, OnKbdKey)
                                     : KBDSetup(OnKbdAttach, OnKbdDetach, OnKbdKey);
        if (err == KDB_ERROR_NONE || err == KDB_ERROR_ALREADY_INITIALIZED) {
            __atomic_store_n(&gPluginKbdReady, 1u, __ATOMIC_RELEASE);
        }
    }
}

void UsbInput_Stop() {
    __atomic_store_n(&gUsbActive, 0u, __ATOMIC_RELEASE);

    if (gHidClientAdded) {
        // Never call HIDTeardown(): other nsyshid clients in the process may be active.
        HIDDelClient(&gHidClient);
        gHidClientAdded = false;
    }
    gHidSetupOk = false;

    for (int i = 0; i < MAX_USB_MICE; ++i) {
        __atomic_store_n(&gMouseSlots[i].attached, 0u, __ATOMIC_RELEASE);
        gMouseSlots[i].handle = 0;
        __atomic_store_n(&gMouseSlots[i].buttons, 0u, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&gMouseAttachedCount, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&gMouseButtonMask, 0u, __ATOMIC_RELEASE);
    __atomic_exchange_n(&gMouseAccumDX, 0, __ATOMIC_ACQ_REL);
    __atomic_exchange_n(&gMouseAccumDY, 0, __ATOMIC_ACQ_REL);
    __atomic_exchange_n(&gMouseAccumWheel, 0, __ATOMIC_ACQ_REL);

    if (__atomic_load_n(&gPluginKbdReady, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&gAppOwnsKbd, __ATOMIC_ACQUIRE)) {
        if (real_KBDTeardown) {
            real_KBDTeardown();
        } else {
            KBDTeardown();
        }
        __atomic_store_n(&gPluginKbdReady, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&gKbdChannelMask, 0u, __ATOMIC_RELEASE);
    }

    ClearAllKeys();
}

void UsbInput_OnAppEnd() {
    UsbInput_Stop();
    __atomic_store_n(&gAppKeyCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppAttachCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppDetachCb, nullptr, __ATOMIC_RELEASE);
    __atomic_store_n(&gAppOwnsKbd, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&gPluginKbdReady, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&gKbdChannelMask, 0u, __ATOMIC_RELEASE);
    gHidSetupOk     = false;
    gHidClientAdded = false;
}

void UsbInput_ResetTransientState() {
    __atomic_exchange_n(&gMouseAccumDX, 0, __ATOMIC_ACQ_REL);
    __atomic_exchange_n(&gMouseAccumDY, 0, __ATOMIC_ACQ_REL);
    __atomic_exchange_n(&gMouseAccumWheel, 0, __ATOMIC_ACQ_REL);
    for (int i = 0; i < MAX_USB_MICE; ++i) {
        __atomic_store_n(&gMouseSlots[i].buttons, 0u, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&gMouseButtonMask, 0u, __ATOMIC_RELEASE);
    ClearAllKeys();
}

bool UsbInput_HasDevice() {
    return (__atomic_load_n(&gMouseAttachedCount, __ATOMIC_ACQUIRE) > 0) ||
           (__atomic_load_n(&gKbdChannelMask, __ATOMIC_ACQUIRE) != 0u);
}

void UsbInput_Poll(UsbInputSnapshot &out) {
    out.dx            = __atomic_exchange_n(&gMouseAccumDX, 0, __ATOMIC_ACQ_REL);
    out.dy            = __atomic_exchange_n(&gMouseAccumDY, 0, __ATOMIC_ACQ_REL);
    out.wheel         = __atomic_exchange_n(&gMouseAccumWheel, 0, __ATOMIC_ACQ_REL);
    out.mouseButtons  = __atomic_load_n(&gMouseButtonMask, __ATOMIC_ACQUIRE);
    out.mouseAttached = (__atomic_load_n(&gMouseAttachedCount, __ATOMIC_ACQUIRE) > 0);
    out.kbdAttached   = (__atomic_load_n(&gKbdChannelMask, __ATOMIC_ACQUIRE) != 0u);

    for (int i = 0; i < 8; ++i) {
        out.keyDownBits[i] = __atomic_load_n(&gKeyDownBits[i], __ATOMIC_ACQUIRE);
    }
}

void UsbInput_EnterConfigMenu() {
    if (__atomic_load_n(&gUsbActive, __ATOMIC_ACQUIRE) == 0u) {
        UsbInput_Start();
    }
}

void UsbInput_ExitConfigMenu() {
    UsbInput_SetCaptureMode(false);
}

void UsbInput_SetCaptureMode(bool enabled) {
    if (enabled) {
        for (int i = 0; i < 8; ++i) {
            gCaptureBaseKeys[i] = __atomic_load_n(&gKeyDownBits[i], __ATOMIC_ACQUIRE);
        }
        gCaptureBaseMouse = __atomic_load_n(&gMouseButtonMask, __ATOMIC_ACQUIRE);
        __atomic_exchange_n(&gCaptureWheelAccum, 0, __ATOMIC_ACQ_REL);
        __atomic_store_n(&gCaptureMode, 1u, __ATOMIC_RELEASE);
    } else {
        const uint32_t wasCapture = __atomic_exchange_n(&gCaptureMode, 0u, __ATOMIC_ACQ_REL);
        __atomic_exchange_n(&gCaptureWheelAccum, 0, __ATOMIC_ACQ_REL);
        if (wasCapture != 0u) {
            gPostCaptureQuietUntilTicks = OSGetSystemTime() + OSMillisecondsToTicks(250);
        }
    }
}

bool UsbInput_IsCaptureMode() {
    return __atomic_load_n(&gCaptureMode, __ATOMIC_ACQUIRE) != 0u;
}

bool UsbInput_InPostCaptureQuietWindow() {
    if (gPostCaptureQuietUntilTicks == 0) {
        return false;
    }
    if (OSGetSystemTime() < gPostCaptureQuietUntilTicks) {
        return true;
    }
    gPostCaptureQuietUntilTicks = 0;
    return false;
}

bool UsbInput_TryCaptureNext(uint16_t &outBinding) {
    if (__atomic_load_n(&gCaptureMode, __ATOMIC_ACQUIRE) == 0u) {
        return false;
    }

    const uint32_t curMouse = __atomic_load_n(&gMouseButtonMask, __ATOMIC_ACQUIRE);
    gCaptureBaseMouse &= curMouse;
    const uint32_t newMouse = curMouse & ~gCaptureBaseMouse;
    for (uint8_t bit = 0; bit < 8u; ++bit) {
        if (newMouse & (1u << bit)) {
            outBinding = MakeMouseBtnBind(bit);
            return true;
        }
    }

    uint32_t curKeys[8];
    for (int i = 0; i < 8; ++i) {
        curKeys[i] = __atomic_load_n(&gKeyDownBits[i], __ATOMIC_ACQUIRE);
        gCaptureBaseKeys[i] &= curKeys[i];
    }

    for (uint16_t code = 0x04u; code <= 0xE7u; ++code) {
        const uint32_t word = code >> 5;
        const uint32_t bit  = 1u << (code & 31u);
        if ((curKeys[word] & ~gCaptureBaseKeys[word]) & bit) {
            outBinding = MakeKeyBind(static_cast<uint8_t>(code));
            return true;
        }
    }

    const int32_t wheel = __atomic_exchange_n(&gCaptureWheelAccum, 0, __ATOMIC_ACQ_REL);
    if (wheel > 0) {
        outBinding = BIND_MOUSE_WHEEL_UP;
        return true;
    }
    if (wheel < 0) {
        outBinding = BIND_MOUSE_WHEEL_DOWN;
        return true;
    }

    return false;
}
