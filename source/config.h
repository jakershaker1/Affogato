#pragma once

#include <cstdint>

struct PluginConfig {
    bool    enabled          = true;
    bool    disableInGames   = true;
    int32_t channelMode      = 0;   // 0=Auto (first free), 1..4 = Ch 0..3
    int32_t mouseSensitivity = 8;   // 1..20
    int32_t cursorHideSec    = 5;   // 0..30 (0 = never)
    int32_t scrollMode       = 0;   // 0=D-Pad Up/Down, 1=Page -/+
    bool    swapMouseButtons = false;
};

using ConfigChangedCallback = void (*)();

void Config_Init(ConfigChangedCallback onChanged);
void Config_Deinit();
const PluginConfig &Config_Get();
