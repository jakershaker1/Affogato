#include "config.h"
#include "title_detect.h"
#include "usb_input.h"
#include "wiimote_emu.h"

#include <wups.h>

WUPS_PLUGIN_NAME("Affogato");
WUPS_PLUGIN_DESCRIPTION("Emulates a Wii Remote using USB keyboard and mouse for Wii U shell navigation.");
WUPS_PLUGIN_VERSION("v1.0.0");
WUPS_PLUGIN_AUTHOR("jakershaker1");
WUPS_PLUGIN_LICENSE("GPLv3");

WUPS_USE_STORAGE("affogato");

namespace {

bool gAppRunning   = false;
bool gIsShellTitle = false;

void ApplyActiveState() {
    if (!gAppRunning) {
        WiimoteEmu_SetActive(false);
        UsbInput_Stop();
        return;
    }

    const PluginConfig &cfg    = Config_Get();
    const bool          active = cfg.enabled && (!cfg.disableInGames || gIsShellTitle);
    WiimoteEmu_SetActive(active);
    if (active) {
        UsbInput_Start();
    } else {
        UsbInput_Stop();
    }
}

void OnConfigChanged() {
    ApplyActiveState();
}

} // namespace

INITIALIZE_PLUGIN() {
    gAppRunning   = false;
    gIsShellTitle = false;
    Config_Init(OnConfigChanged);
}

DEINITIALIZE_PLUGIN() {
    gAppRunning   = false;
    gIsShellTitle = false;
    UsbInput_OnAppEnd();
    WiimoteEmu_OnAppEnd();
    Config_Deinit();
}

ON_APPLICATION_START() {
    gAppRunning   = true;
    gIsShellTitle = IsWiiUShellTitle();
    WiimoteEmu_OnAppStart();
    ApplyActiveState();
}

ON_APPLICATION_ENDS() {
    gAppRunning   = false;
    gIsShellTitle = false;
    UsbInput_OnAppEnd();
    WiimoteEmu_OnAppEnd();
}

ON_RELEASE_FOREGROUND() {
    UsbInput_ResetTransientState();
    WiimoteEmu_ResetButtons();
}

ON_ACQUIRED_FOREGROUND() {
    UsbInput_ResetTransientState();
    WiimoteEmu_ResetButtons();
    ApplyActiveState();
}
