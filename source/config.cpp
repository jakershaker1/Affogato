#include "config.h"

#include <wups/config/WUPSConfigItemBoolean.h>
#include <wups/config/WUPSConfigItemIntegerRange.h>
#include <wups/config/WUPSConfigItemMultipleValues.h>
#include <wups/config_api.h>
#include <wups/storage.h>

#include <algorithm>
#include <atomic>

namespace {

constexpr const char *KEY_ENABLED            = "enabled";
constexpr const char *KEY_DISABLE_IN_GAMES   = "disableInGames";
constexpr const char *KEY_CHANNEL_MODE       = "channelMode";
constexpr const char *KEY_MOUSE_SENSITIVITY  = "mouseSensitivity";
constexpr const char *KEY_CURSOR_HIDE_SEC    = "cursorHideSec";
constexpr const char *KEY_SCROLL_MODE        = "scrollMode";
constexpr const char *KEY_SWAP_MOUSE_BUTTONS = "swapMouseButtons";

PluginConfig          gConfig{};
ConfigChangedCallback gOnChanged = nullptr;
bool                  gDirty     = false;

int32_t ClampRange(int32_t val, int32_t lo, int32_t hi) {
    return std::max(lo, std::min(val, hi));
}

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

void OnMouseSensitivityChanged(ConfigItemIntegerRange *, int32_t newValue) {
    gConfig.mouseSensitivity = ClampRange(newValue, 1, 20);
    WUPSStorageAPI::Store(KEY_MOUSE_SENSITIVITY, gConfig.mouseSensitivity);
    gDirty = true;
}

void OnCursorHideSecChanged(ConfigItemIntegerRange *, int32_t newValue) {
    gConfig.cursorHideSec = ClampRange(newValue, 0, 30);
    WUPSStorageAPI::Store(KEY_CURSOR_HIDE_SEC, gConfig.cursorHideSec);
    gDirty = true;
}

void OnScrollModeChanged(ConfigItemMultipleValues *, uint32_t newValue) {
    gConfig.scrollMode = ClampRange(static_cast<int32_t>(newValue), 0, 1);
    WUPSStorageAPI::Store(KEY_SCROLL_MODE, gConfig.scrollMode);
    gDirty = true;
}

void OnSwapMouseButtonsChanged(ConfigItemBoolean *, bool newValue) {
    gConfig.swapMouseButtons = newValue;
    WUPSStorageAPI::Store(KEY_SWAP_MOUSE_BUTTONS, newValue);
    gDirty = true;
}

WUPSConfigAPICallbackStatus ConfigMenuOpenedCallback(WUPSConfigCategoryHandle root) {
    gDirty = false;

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

    if (WUPSConfigItemIntegerRange_AddToCategory(
                root, KEY_MOUSE_SENSITIVITY, "Mouse Sensitivity",
                8, ClampRange(gConfig.mouseSensitivity, 1, 20), 1, 20,
                OnMouseSensitivityChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (WUPSConfigItemIntegerRange_AddToCategory(
                root, KEY_CURSOR_HIDE_SEC, "Auto-hide Cursor (sec, 0=Never)",
                5, ClampRange(gConfig.cursorHideSec, 0, 30), 0, 30,
                OnCursorHideSecChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    static ConfigItemMultipleValuesPair sScrollValues[] = {
            {0, "D-Pad Up/Down"},
            {1, "Page -/+"},
    };
    const int curScrollIdx = ClampRange(gConfig.scrollMode, 0, 1);
    if (WUPSConfigItemMultipleValues_AddToCategory(
                root, KEY_SCROLL_MODE, "Scroll Wheel",
                0, curScrollIdx,
                sScrollValues, 2, OnScrollModeChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    if (WUPSConfigItemBoolean_AddToCategory(
                root, KEY_SWAP_MOUSE_BUTTONS, "Swap Left/Right Click (A/B)",
                false, gConfig.swapMouseButtons, OnSwapMouseButtonsChanged) != WUPSCONFIG_API_RESULT_SUCCESS) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }

    return WUPSCONFIG_API_CALLBACK_RESULT_SUCCESS;
}

void ConfigMenuClosedCallback() {
    if (gDirty) {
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

    WUPSStorageAPI::GetOrStoreDefault(KEY_ENABLED, gConfig.enabled, true);
    WUPSStorageAPI::GetOrStoreDefault(KEY_DISABLE_IN_GAMES, gConfig.disableInGames, true);
    WUPSStorageAPI::GetOrStoreDefault(KEY_CHANNEL_MODE, gConfig.channelMode, static_cast<int32_t>(0));
    WUPSStorageAPI::GetOrStoreDefault(KEY_MOUSE_SENSITIVITY, gConfig.mouseSensitivity, static_cast<int32_t>(8));
    WUPSStorageAPI::GetOrStoreDefault(KEY_CURSOR_HIDE_SEC, gConfig.cursorHideSec, static_cast<int32_t>(5));
    WUPSStorageAPI::GetOrStoreDefault(KEY_SCROLL_MODE, gConfig.scrollMode, static_cast<int32_t>(0));
    WUPSStorageAPI::GetOrStoreDefault(KEY_SWAP_MOUSE_BUTTONS, gConfig.swapMouseButtons, false);

    gConfig.channelMode      = ClampRange(gConfig.channelMode, 0, 4);
    gConfig.mouseSensitivity = ClampRange(gConfig.mouseSensitivity, 1, 20);
    gConfig.cursorHideSec    = ClampRange(gConfig.cursorHideSec, 0, 30);
    gConfig.scrollMode       = ClampRange(gConfig.scrollMode, 0, 1);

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
