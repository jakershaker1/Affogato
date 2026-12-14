#pragma once

#include "input_binding.h"

#include <cstdint>

struct PluginConfig {
    // General
    bool    enabled        = true;
    bool    disableInGames = true;
    int32_t channelMode    = 0; // 0=Auto (first free), 1..4 = Ch 0..3

    // Button Mappings
    InputBinding primaryBind[WIIMOTE_BTN_COUNT]   = {};
    InputBinding secondaryBind[WIIMOTE_BTN_COUNT] = {};

    // Mouse & Pointer
    bool          mousePointerEnabled = true;
    int32_t       mouseSensX          = 8; // 1..20
    int32_t       mouseSensY          = 8; // 1..20
    bool          invertMouseX        = false;
    bool          invertMouseY        = false;
    int32_t       cursorHideSec       = 5; // 0..30 (0 = never)
    InputBinding  centerCursorBind    = BIND_NONE;
    WiimoteAction wheelUpAction       = WIIMOTE_ACTION_UP;
    WiimoteAction wheelDownAction     = WIIMOTE_ACTION_DOWN;
    int32_t       wheelPulseMs        = 50; // 20..250

    // Keyboard Pointer & Motion
    InputBinding ptrUpBind    = BIND_NONE;
    InputBinding ptrDownBind  = BIND_NONE;
    InputBinding ptrLeftBind  = BIND_NONE;
    InputBinding ptrRightBind = BIND_NONE;
    int32_t      keyPtrSpeed  = 8; // 1..20
    InputBinding shakeBind    = BIND_NONE;
    bool         sidewaysDpad = false;
};

using ConfigChangedCallback = void (*)();

void                Config_Init(ConfigChangedCallback onChanged);
void                Config_Deinit();
const PluginConfig &Config_Get();
void                Config_ResetMappingsToDefault();
