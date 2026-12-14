#include "config.h"

#include "config_item_binding.h"
#include "usb_input.h"

#include <wups/config/WUPSConfigItemBoolean.h>
#include <wups/config/WUPSConfigItemIntegerRange.h>
#include <wups/config/WUPSConfigItemMultipleValues.h>
#include <wups/config_api.h>
#include <wups/storage.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

constexpr const char *KEY_ENABLED               = "enabled";
constexpr const char *KEY_DISABLE_IN_GAMES      = "disableInGames";
constexpr const char *KEY_CHANNEL_MODE          = "channelMode";
constexpr const char *KEY_MOUSE_POINTER_ENABLED = "mousePointerEnabled";
constexpr const char *KEY_MOUSE_SENS_X          = "mouseSensX";
constexpr const char *KEY_MOUSE_SENS_Y          = "mouseSensY";
constexpr const char *KEY_INVERT_MOUSE_X        = "invertMouseX";
constexpr const char *KEY_INVERT_MOUSE_Y        = "invertMouseY";
constexpr const char *KEY_CURSOR_HIDE_SEC       = "cursorHideSec";
constexpr const char *KEY_CENTER_CURSOR_BIND    = "centerCursorBind";
constexpr const char *KEY_WHEEL_UP_ACTION       = "wheelUpAction";
constexpr const char *KEY_WHEEL_DOWN_ACTION     = "wheelDownAction";
constexpr const char *KEY_WHEEL_PULSE_MS        = "wheelPulseMs";
constexpr const char *KEY_PTR_UP_BIND           = "ptrUpBind";
constexpr const char *KEY_PTR_DOWN_BIND         = "ptrDownBind";
constexpr const char *KEY_PTR_LEFT_BIND         = "ptrLeftBind";
constexpr const char *KEY_PTR_RIGHT_BIND        = "ptrRightBind";
constexpr const char *KEY_KEY_PTR_SPEED         = "keyPtrSpeed";
constexpr const char *KEY_SHAKE_BIND            = "shakeBind";
constexpr const char *KEY_SIDEWAYS_DPAD         = "sidewaysDpad";

constexpr InputBinding kDefaultPrimary[WIIMOTE_BTN_COUNT] = {
        MakeMouseBtnBind(0), // A -> Left Click
        MakeMouseBtnBind(1), // B -> Right Click
        MakeKeyBind(0x52),   // Up -> Up Arrow
        MakeKeyBind(0x51),   // Down -> Down Arrow
        MakeKeyBind(0x50),   // Left -> Left Arrow
        MakeKeyBind(0x4F),   // Right -> Right Arrow
        MakeMouseBtnBind(4), // Plus -> Mouse Forward
        MakeMouseBtnBind(3), // Minus -> Mouse Back
        MakeMouseBtnBind(2), // Home -> Middle Click
        MakeKeyBind(0x1E),   // 1 -> Key 1
        MakeKeyBind(0x1F),   // 2 -> Key 2
};

constexpr InputBinding kDefaultSecondary[WIIMOTE_BTN_COUNT] = {
        MakeKeyBind(0x28), // A -> Enter
        MakeKeyBind(0x29), // B -> Escape
        MakeKeyBind(0x1A), // Up -> W
        MakeKeyBind(0x16), // Down -> S
        MakeKeyBind(0x04), // Left -> A
        MakeKeyBind(0x07), // Right -> D
        MakeKeyBind(0x2E), // Plus -> =
        MakeKeyBind(0x2D), // Minus -> -
        MakeKeyBind(0x4A), // Home -> Home
        MakeKeyBind(0x59), // 1 -> Numpad 1
        MakeKeyBind(0x5A), // 2 -> Numpad 2
};

constexpr const char *kPrimaryKeys[WIIMOTE_BTN_COUNT] = {
        "bind_p_a",     "bind_p_b",    "bind_p_up",   "bind_p_down",
        "bind_p_left",  "bind_p_right","bind_p_plus", "bind_p_minus",
        "bind_p_home",  "bind_p_1",    "bind_p_2",
};

constexpr const char *kSecondaryKeys[WIIMOTE_BTN_COUNT] = {
        "bind_s_a",     "bind_s_b",    "bind_s_up",   "bind_s_down",
        "bind_s_left",  "bind_s_right","bind_s_plus", "bind_s_minus",
        "bind_s_home",  "bind_s_1",    "bind_s_2",
};

PluginConfig          gConfig{};
ConfigChangedCallback gOnChanged         = nullptr;
bool                  gDirty             = false;
bool                  gResetAllRequested = false;

int32_t ClampRange(int32_t val, int32_t lo, int32_t hi) {
    return std::max(lo, std::min(val, hi));
}

void ApplyDefaultMappings(PluginConfig &cfg) {
    for (int i = 0; i < WIIMOTE_BTN_COUNT; ++i) {
        cfg.primaryBind[i]   = kDefaultPrimary[i];
        cfg.secondaryBind[i] = kDefaultSecondary[i];
    }
    cfg.mousePointerEnabled = true;
    cfg.mouseSensX          = 8;
    cfg.mouseSensY          = 8;
    cfg.invertMouseX        = false;
    cfg.invertMouseY        = false;
    cfg.cursorHideSec       = 5;
    cfg.centerCursorBind    = BIND_NONE;
    cfg.wheelUpAction       = WIIMOTE_ACTION_UP;
    cfg.wheelDownAction     = WIIMOTE_ACTION_DOWN;
    cfg.wheelPulseMs        = 50;
    cfg.ptrUpBind           = BIND_NONE;
    cfg.ptrDownBind         = BIND_NONE;
    cfg.ptrLeftBind         = BIND_NONE;
    cfg.ptrRightBind        = BIND_NONE;
    cfg.keyPtrSpeed         = 8;
    cfg.shakeBind           = BIND_NONE;
    cfg.sidewaysDpad        = false;
}

void LoadBinding(const char *key, InputBinding &outBind, InputBinding defaultVal) {
    uint32_t stored = static_cast<uint32_t>(defaultVal);
    WUPSStorageAPI::GetOrStoreDefault(key, stored, static_cast<uint32_t>(defaultVal));
    const auto cand = static_cast<InputBinding>(stored & 0xFFFFu);
    outBind         = InputBinding_IsValid(cand) ? cand : defaultVal;
}

void StoreBinding(const char *key, InputBinding bind) {
    WUPSStorageAPI::Store(key, static_cast<uint32_t>(bind));
}

void StoreAllMappingsToStorage(const PluginConfig &cfg) {
    for (int i = 0; i < WIIMOTE_BTN_COUNT; ++i) {
        StoreBinding(kPrimaryKeys[i], cfg.primaryBind[i]);
        StoreBinding(kSecondaryKeys[i], cfg.secondaryBind[i]);
    }
    WUPSStorageAPI::Store(KEY_MOUSE_POINTER_ENABLED, cfg.mousePointerEnabled);
    WUPSStorageAPI::Store(KEY_MOUSE_SENS_X, cfg.mouseSensX);
    WUPSStorageAPI::Store(KEY_MOUSE_SENS_Y, cfg.mouseSensY);
    WUPSStorageAPI::Store(KEY_INVERT_MOUSE_X, cfg.invertMouseX);
    WUPSStorageAPI::Store(KEY_INVERT_MOUSE_Y, cfg.invertMouseY);
    WUPSStorageAPI::Store(KEY_CURSOR_HIDE_SEC, cfg.cursorHideSec);
    StoreBinding(KEY_CENTER_CURSOR_BIND, cfg.centerCursorBind);
    WUPSStorageAPI::Store(KEY_WHEEL_UP_ACTION, static_cast<uint32_t>(cfg.wheelUpAction));
    WUPSStorageAPI::Store(KEY_WHEEL_DOWN_ACTION, static_cast<uint32_t>(cfg.wheelDownAction));
    WUPSStorageAPI::Store(KEY_WHEEL_PULSE_MS, cfg.wheelPulseMs);
    StoreBinding(KEY_PTR_UP_BIND, cfg.ptrUpBind);
    StoreBinding(KEY_PTR_DOWN_BIND, cfg.ptrDownBind);
    StoreBinding(KEY_PTR_LEFT_BIND, cfg.ptrLeftBind);
    StoreBinding(KEY_PTR_RIGHT_BIND, cfg.ptrRightBind);
    WUPSStorageAPI::Store(KEY_KEY_PTR_SPEED, cfg.keyPtrSpeed);
    StoreBinding(KEY_SHAKE_BIND, cfg.shakeBind);
    WUPSStorageAPI::Store(KEY_SIDEWAYS_DPAD, cfg.sidewaysDpad);
}

// ---------------------------------------------------------------------------
// Config Menu Callbacks
// ---------------------------------------------------------------------------

void OnEnabledChanged(ConfigItemBoolean *, bool newValue) {
    gConfig.enabled = newValue;
    WUPSStorageAPI::Store(KEY_ENABLED, newValue);
    gDirty = true;
}

void OnDisableInGamesChanged(ConfigItemBoolean *, bool newValue) {
    gConfig.disableInGames = newValue;
    WUPSStorageAPI::Store(KEY_DISABLE_IN_GAMES, newValue);
    gDirty = true;
}

void OnChannelModeChanged(ConfigItemMultipleValues *, uint32_t newValue) {
    gConfig.channelMode = ClampRange(static_cast<int32_t>(newValue), 0, 4);
    WUPSStorageAPI::Store(KEY_CHANNEL_MODE, gConfig.channelMode);
    gDirty = true;
}

void OnPrimaryBindingChanged(ConfigItemBinding *item, InputBinding newValue) {
    if (gResetAllRequested || !item || !item->identifier) {
        return;
    }
    const int idx = std::atoi(item->identifier);
    if (idx >= 0 && idx < WIIMOTE_BTN_COUNT) {
        gConfig.primaryBind[idx] = newValue;
        StoreBinding(kPrimaryKeys[idx], newValue);
        gDirty = true;
    }
}

void OnSecondaryBindingChanged(ConfigItemBinding *item, InputBinding newValue) {
    if (gResetAllRequested || !item || !item->identifier) {
        return;
    }
    const int idx = std::atoi(item->identifier);
    if (idx >= 0 && idx < WIIMOTE_BTN_COUNT) {
        gConfig.secondaryBind[idx] = newValue;
        StoreBinding(kSecondaryKeys[idx], newValue);
        gDirty = true;
    }
}

void OnMousePointerEnabledChanged(ConfigItemBoolean *, bool newValue) {
    if (gResetAllRequested) return;
    gConfig.mousePointerEnabled = newValue;
    WUPSStorageAPI::Store(KEY_MOUSE_POINTER_ENABLED, newValue);
    gDirty = true;
}

void OnMouseSensXChanged(ConfigItemIntegerRange *, int32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.mouseSensX = ClampRange(newValue, 1, 20);
    WUPSStorageAPI::Store(KEY_MOUSE_SENS_X, gConfig.mouseSensX);
    gDirty = true;
}

void OnMouseSensYChanged(ConfigItemIntegerRange *, int32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.mouseSensY = ClampRange(newValue, 1, 20);
    WUPSStorageAPI::Store(KEY_MOUSE_SENS_Y, gConfig.mouseSensY);
    gDirty = true;
}

void OnInvertMouseXChanged(ConfigItemBoolean *, bool newValue) {
    if (gResetAllRequested) return;
    gConfig.invertMouseX = newValue;
    WUPSStorageAPI::Store(KEY_INVERT_MOUSE_X, newValue);
    gDirty = true;
}

void OnInvertMouseYChanged(ConfigItemBoolean *, bool newValue) {
    if (gResetAllRequested) return;
    gConfig.invertMouseY = newValue;
    WUPSStorageAPI::Store(KEY_INVERT_MOUSE_Y, newValue);
    gDirty = true;
}

void OnCursorHideSecChanged(ConfigItemIntegerRange *, int32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.cursorHideSec = ClampRange(newValue, 0, 30);
    WUPSStorageAPI::Store(KEY_CURSOR_HIDE_SEC, gConfig.cursorHideSec);
    gDirty = true;
}

void OnCenterCursorBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.centerCursorBind = newValue;
    StoreBinding(KEY_CENTER_CURSOR_BIND, newValue);
    gDirty = true;
}

void OnWheelUpActionChanged(ConfigItemMultipleValues *, uint32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.wheelUpAction = (newValue < WIIMOTE_ACTION_COUNT)
                                    ? static_cast<WiimoteAction>(newValue)
                                    : WIIMOTE_ACTION_NONE;
    WUPSStorageAPI::Store(KEY_WHEEL_UP_ACTION, static_cast<uint32_t>(gConfig.wheelUpAction));
    gDirty = true;
}

void OnWheelDownActionChanged(ConfigItemMultipleValues *, uint32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.wheelDownAction = (newValue < WIIMOTE_ACTION_COUNT)
                                      ? static_cast<WiimoteAction>(newValue)
                                      : WIIMOTE_ACTION_NONE;
    WUPSStorageAPI::Store(KEY_WHEEL_DOWN_ACTION, static_cast<uint32_t>(gConfig.wheelDownAction));
    gDirty = true;
}

void OnWheelPulseMsChanged(ConfigItemIntegerRange *, int32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.wheelPulseMs = ClampRange(newValue, 20, 250);
    WUPSStorageAPI::Store(KEY_WHEEL_PULSE_MS, gConfig.wheelPulseMs);
    gDirty = true;
}

void OnPtrUpBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.ptrUpBind = newValue;
    StoreBinding(KEY_PTR_UP_BIND, newValue);
    gDirty = true;
}

void OnPtrDownBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.ptrDownBind = newValue;
    StoreBinding(KEY_PTR_DOWN_BIND, newValue);
    gDirty = true;
}

void OnPtrLeftBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.ptrLeftBind = newValue;
    StoreBinding(KEY_PTR_LEFT_BIND, newValue);
    gDirty = true;
}

void OnPtrRightBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.ptrRightBind = newValue;
    StoreBinding(KEY_PTR_RIGHT_BIND, newValue);
    gDirty = true;
}

void OnKeyPtrSpeedChanged(ConfigItemIntegerRange *, int32_t newValue) {
    if (gResetAllRequested) return;
    gConfig.keyPtrSpeed = ClampRange(newValue, 1, 20);
    WUPSStorageAPI::Store(KEY_KEY_PTR_SPEED, gConfig.keyPtrSpeed);
    gDirty = true;
}

void OnShakeBindChanged(ConfigItemBinding *, InputBinding newValue) {
    if (gResetAllRequested) return;
    gConfig.shakeBind = newValue;
    StoreBinding(KEY_SHAKE_BIND, newValue);
    gDirty = true;
}

void OnSidewaysDpadChanged(ConfigItemBoolean *, bool newValue) {
    if (gResetAllRequested) return;
    gConfig.sidewaysDpad = newValue;
    WUPSStorageAPI::Store(KEY_SIDEWAYS_DPAD, newValue);
    gDirty = true;
}

void OnResetAllMappingsPressed() {
    gResetAllRequested = true;
    Config_ResetMappingsToDefault();
}

bool AddButtonMappingCategory(WUPSConfigCategoryHandle root, const char *title,
                              const InputBinding defaults[WIIMOTE_BTN_COUNT],
                              const InputBinding current[WIIMOTE_BTN_COUNT],
                              BindingValueChangedCallback cb) {
    WUPSConfigCategoryHandle cat{};
    const WUPSConfigAPICreateCategoryOptionsV1 opts = {.name = title};
    if (WUPSConfigAPI_Category_Create(opts, &cat) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return false;
    }

    for (int i = 0; i < WIIMOTE_BTN_COUNT; ++i) {
        char idBuf[8];
        std::snprintf(idBuf, sizeof(idBuf), "%d", i);
        const auto btnIdx = static_cast<WiimoteButtonIdx>(i);
        if (AffogatoConfigItemBinding_AddToCategory(
                    cat, idBuf, WiimoteButtonIdx_GetLabel(btnIdx),
                    defaults[i], current[i], cb) != WUPSCONFIG_API_RESULT_SUCCESS) {
            WUPSConfigAPI_Category_Destroy(cat);
            return false;
        }
    }

    if (WUPSConfigAPI_Category_AddCategory(root, cat) != WUPSCONFIG_API_RESULT_SUCCESS) {
        WUPSConfigAPI_Category_Destroy(cat);
        return false;
    }
    return true;
}

bool AddMousePointerCategory(WUPSConfigCategoryHandle root) {
    WUPSConfigCategoryHandle cat{};
    const WUPSConfigAPICreateCategoryOptionsV1 opts = {.name = "Mouse & Pointer"};
    if (WUPSConfigAPI_Category_Create(opts, &cat) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return false;
    }

    static ConfigItemMultipleValuesPair sActionPairs[] = {
            {WIIMOTE_ACTION_NONE, "None"},
            {WIIMOTE_ACTION_A, "A Button"},
            {WIIMOTE_ACTION_B, "B Button"},
            {WIIMOTE_ACTION_UP, "D-Pad Up"},
            {WIIMOTE_ACTION_DOWN, "D-Pad Down"},
            {WIIMOTE_ACTION_LEFT, "D-Pad Left"},
            {WIIMOTE_ACTION_RIGHT, "D-Pad Right"},
            {WIIMOTE_ACTION_PLUS, "+ (Plus)"},
            {WIIMOTE_ACTION_MINUS, "- (Minus)"},
            {WIIMOTE_ACTION_HOME, "HOME"},
            {WIIMOTE_ACTION_ONE, "1 Button"},
            {WIIMOTE_ACTION_TWO, "2 Button"},
    };
    constexpr int sActionCount = static_cast<int>(sizeof(sActionPairs) / sizeof(sActionPairs[0]));

    const int curUpIdx   = ClampRange(static_cast<int32_t>(gConfig.wheelUpAction), 0, sActionCount - 1);
    const int curDownIdx = ClampRange(static_cast<int32_t>(gConfig.wheelDownAction), 0, sActionCount - 1);

    const bool ok =
            (WUPSConfigItemBoolean_AddToCategory(
                     cat, KEY_MOUSE_POINTER_ENABLED, "Mouse Pointer Enabled",
                     true, gConfig.mousePointerEnabled, OnMousePointerEnabledChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemIntegerRange_AddToCategory(
                     cat, KEY_MOUSE_SENS_X, "Mouse Sensitivity X",
                     8, ClampRange(gConfig.mouseSensX, 1, 20), 1, 20, OnMouseSensXChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemIntegerRange_AddToCategory(
                     cat, KEY_MOUSE_SENS_Y, "Mouse Sensitivity Y",
                     8, ClampRange(gConfig.mouseSensY, 1, 20), 1, 20, OnMouseSensYChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemBoolean_AddToCategory(
                     cat, KEY_INVERT_MOUSE_X, "Invert Mouse X",
                     false, gConfig.invertMouseX, OnInvertMouseXChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemBoolean_AddToCategory(
                     cat, KEY_INVERT_MOUSE_Y, "Invert Mouse Y",
                     false, gConfig.invertMouseY, OnInvertMouseYChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemIntegerRange_AddToCategory(
                     cat, KEY_CURSOR_HIDE_SEC, "Auto-hide Cursor (sec, 0=Never)",
                     5, ClampRange(gConfig.cursorHideSec, 0, 30), 0, 30, OnCursorHideSecChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_CENTER_CURSOR_BIND, "Center Cursor Hotkey",
                     BIND_NONE, gConfig.centerCursorBind, OnCenterCursorBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemMultipleValues_AddToCategory(
                     cat, KEY_WHEEL_UP_ACTION, "Scroll Wheel Up",
                     WIIMOTE_ACTION_UP, curUpIdx, sActionPairs, sActionCount, OnWheelUpActionChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemMultipleValues_AddToCategory(
                     cat, KEY_WHEEL_DOWN_ACTION, "Scroll Wheel Down",
                     WIIMOTE_ACTION_DOWN, curDownIdx, sActionPairs, sActionCount, OnWheelDownActionChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemIntegerRange_AddToCategory(
                     cat, KEY_WHEEL_PULSE_MS, "Scroll Wheel Pulse (ms)",
                     50, ClampRange(gConfig.wheelPulseMs, 20, 250), 20, 250, OnWheelPulseMsChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigAPI_Category_AddCategory(root, cat) == WUPSCONFIG_API_RESULT_SUCCESS);

    if (!ok) {
        WUPSConfigAPI_Category_Destroy(cat);
    }
    return ok;
}

bool AddKeyboardPointerMotionCategory(WUPSConfigCategoryHandle root) {
    WUPSConfigCategoryHandle cat{};
    const WUPSConfigAPICreateCategoryOptionsV1 opts = {.name = "Keyboard Pointer & Motion"};
    if (WUPSConfigAPI_Category_Create(opts, &cat) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return false;
    }

    const bool ok =
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_PTR_UP_BIND, "Move Pointer Up",
                     BIND_NONE, gConfig.ptrUpBind, OnPtrUpBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_PTR_DOWN_BIND, "Move Pointer Down",
                     BIND_NONE, gConfig.ptrDownBind, OnPtrDownBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_PTR_LEFT_BIND, "Move Pointer Left",
                     BIND_NONE, gConfig.ptrLeftBind, OnPtrLeftBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_PTR_RIGHT_BIND, "Move Pointer Right",
                     BIND_NONE, gConfig.ptrRightBind, OnPtrRightBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemIntegerRange_AddToCategory(
                     cat, KEY_KEY_PTR_SPEED, "Keyboard Pointer Speed",
                     8, ClampRange(gConfig.keyPtrSpeed, 1, 20), 1, 20, OnKeyPtrSpeedChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (AffogatoConfigItemBinding_AddToCategory(
                     cat, KEY_SHAKE_BIND, "Wiimote Shake",
                     BIND_NONE, gConfig.shakeBind, OnShakeBindChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigItemBoolean_AddToCategory(
                     cat, KEY_SIDEWAYS_DPAD, "Sideways Wiimote D-Pad",
                     false, gConfig.sidewaysDpad, OnSidewaysDpadChanged) == WUPSCONFIG_API_RESULT_SUCCESS) &&
            (WUPSConfigAPI_Category_AddCategory(root, cat) == WUPSCONFIG_API_RESULT_SUCCESS);

    if (!ok) {
        WUPSConfigAPI_Category_Destroy(cat);
    }
    return ok;
}

WUPSConfigAPICallbackStatus ConfigMenuOpenedCallback(WUPSConfigCategoryHandle root) {
    gDirty             = false;
    gResetAllRequested = false;

    UsbInput_EnterConfigMenu();

    if (WUPSConfigItemBoolean_AddToCategory(
                root, KEY_ENABLED, "Enable Affogato",
                true, gConfig.enabled, OnEnabledChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (WUPSConfigItemBoolean_AddToCategory(
                root, KEY_DISABLE_IN_GAMES, "Disable in games (Wii U shell only)",
                true, gConfig.disableInGames, OnDisableInGamesChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    static ConfigItemMultipleValuesPair sChannelValues[] = {
            {0, "Auto (First Free)"},
            {1, "Player 1 (Ch 0)"},
            {2, "Player 2 (Ch 1)"},
            {3, "Player 3 (Ch 2)"},
            {4, "Player 4 (Ch 3)"},
    };
    const int curChannelIdx = ClampRange(gConfig.channelMode, 0, 4);
    if (WUPSConfigItemMultipleValues_AddToCategory(
                root, KEY_CHANNEL_MODE, "Wiimote Channel",
                0, curChannelIdx,
                sChannelValues, 5, OnChannelModeChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (!AddButtonMappingCategory(root, "Button Mappings (Primary)",
                                  kDefaultPrimary, gConfig.primaryBind, OnPrimaryBindingChanged)) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (!AddButtonMappingCategory(root, "Button Mappings (Secondary)",
                                  kDefaultSecondary, gConfig.secondaryBind, OnSecondaryBindingChanged)) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (!AddMousePointerCategory(root)) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (!AddKeyboardPointerMotionCategory(root)) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (AffogatoConfigItemAction_AddToCategory(
                root, "Reset All Mappings to Defaults", OnResetAllMappingsPressed) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    return WUPSCONFIG_API_CALLBACK_RESULT_SUCCESS;
}

void ConfigMenuClosedCallback() {
    UsbInput_ExitConfigMenu();
    if (gResetAllRequested) {
        Config_ResetMappingsToDefault();
        gResetAllRequested = false;
        gDirty             = false;
    } else if (gDirty) {
        WUPSStorageAPI::SaveStorage(false);
        gDirty = false;
    }
    if (gOnChanged) {
        gOnChanged();
    }
}

} // namespace

void Config_Init(ConfigChangedCallback onChanged) {
    gOnChanged = onChanged;
    gConfig    = PluginConfig{};
    ApplyDefaultMappings(gConfig);

    WUPSStorageAPI::GetOrStoreDefault(KEY_ENABLED, gConfig.enabled, true);
    WUPSStorageAPI::GetOrStoreDefault(KEY_DISABLE_IN_GAMES, gConfig.disableInGames, true);
    WUPSStorageAPI::GetOrStoreDefault(KEY_CHANNEL_MODE, gConfig.channelMode, static_cast<int32_t>(0));
    gConfig.channelMode = ClampRange(gConfig.channelMode, 0, 4);

    for (int i = 0; i < WIIMOTE_BTN_COUNT; ++i) {
        LoadBinding(kPrimaryKeys[i], gConfig.primaryBind[i], kDefaultPrimary[i]);
        LoadBinding(kSecondaryKeys[i], gConfig.secondaryBind[i], kDefaultSecondary[i]);
    }

    WUPSStorageAPI::GetOrStoreDefault(KEY_MOUSE_POINTER_ENABLED, gConfig.mousePointerEnabled, true);
    WUPSStorageAPI::GetOrStoreDefault(KEY_MOUSE_SENS_X, gConfig.mouseSensX, static_cast<int32_t>(8));
    WUPSStorageAPI::GetOrStoreDefault(KEY_MOUSE_SENS_Y, gConfig.mouseSensY, static_cast<int32_t>(8));
    WUPSStorageAPI::GetOrStoreDefault(KEY_INVERT_MOUSE_X, gConfig.invertMouseX, false);
    WUPSStorageAPI::GetOrStoreDefault(KEY_INVERT_MOUSE_Y, gConfig.invertMouseY, false);
    WUPSStorageAPI::GetOrStoreDefault(KEY_CURSOR_HIDE_SEC, gConfig.cursorHideSec, static_cast<int32_t>(5));
    LoadBinding(KEY_CENTER_CURSOR_BIND, gConfig.centerCursorBind, BIND_NONE);

    uint32_t wheelUp = static_cast<uint32_t>(WIIMOTE_ACTION_UP);
    WUPSStorageAPI::GetOrStoreDefault(KEY_WHEEL_UP_ACTION, wheelUp, static_cast<uint32_t>(WIIMOTE_ACTION_UP));
    gConfig.wheelUpAction = (wheelUp < WIIMOTE_ACTION_COUNT)
                                    ? static_cast<WiimoteAction>(wheelUp)
                                    : WIIMOTE_ACTION_UP;

    uint32_t wheelDown = static_cast<uint32_t>(WIIMOTE_ACTION_DOWN);
    WUPSStorageAPI::GetOrStoreDefault(KEY_WHEEL_DOWN_ACTION, wheelDown, static_cast<uint32_t>(WIIMOTE_ACTION_DOWN));
    gConfig.wheelDownAction = (wheelDown < WIIMOTE_ACTION_COUNT)
                                      ? static_cast<WiimoteAction>(wheelDown)
                                      : WIIMOTE_ACTION_DOWN;

    WUPSStorageAPI::GetOrStoreDefault(KEY_WHEEL_PULSE_MS, gConfig.wheelPulseMs, static_cast<int32_t>(50));

    LoadBinding(KEY_PTR_UP_BIND, gConfig.ptrUpBind, BIND_NONE);
    LoadBinding(KEY_PTR_DOWN_BIND, gConfig.ptrDownBind, BIND_NONE);
    LoadBinding(KEY_PTR_LEFT_BIND, gConfig.ptrLeftBind, BIND_NONE);
    LoadBinding(KEY_PTR_RIGHT_BIND, gConfig.ptrRightBind, BIND_NONE);
    WUPSStorageAPI::GetOrStoreDefault(KEY_KEY_PTR_SPEED, gConfig.keyPtrSpeed, static_cast<int32_t>(8));
    LoadBinding(KEY_SHAKE_BIND, gConfig.shakeBind, BIND_NONE);
    WUPSStorageAPI::GetOrStoreDefault(KEY_SIDEWAYS_DPAD, gConfig.sidewaysDpad, false);

    gConfig.mouseSensX    = ClampRange(gConfig.mouseSensX, 1, 20);
    gConfig.mouseSensY    = ClampRange(gConfig.mouseSensY, 1, 20);
    gConfig.cursorHideSec = ClampRange(gConfig.cursorHideSec, 0, 30);
    gConfig.wheelPulseMs  = ClampRange(gConfig.wheelPulseMs, 20, 250);
    gConfig.keyPtrSpeed   = ClampRange(gConfig.keyPtrSpeed, 1, 20);

    WUPSStorageAPI::SaveStorage(false);

    WUPSConfigAPIOptionsV1 options = {.name = "Affogato"};
    WUPSConfigAPI_Init(options, ConfigMenuOpenedCallback, ConfigMenuClosedCallback);
}

void Config_Deinit() {
    gOnChanged = nullptr;
}

const PluginConfig &Config_Get() {
    return gConfig;
}

void Config_ResetMappingsToDefault() {
    ApplyDefaultMappings(gConfig);
    StoreAllMappingsToStorage(gConfig);
    WUPSStorageAPI::SaveStorage(false);
}
