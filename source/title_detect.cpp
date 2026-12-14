#include "title_detect.h"

#include <coreinit/dynload.h>
#include <coreinit/title.h>
#include <sysapp/title.h>

#include <cctype>
#include <cstdint>
#include <cstring>

namespace {

bool EndsWithCaseInsensitive(const char *str, const char *suffix) {
    if (!str || !suffix) {
        return false;
    }
    const size_t strLen    = std::strlen(str);
    const size_t suffixLen = std::strlen(suffix);
    if (suffixLen > strLen) {
        return false;
    }
    const char *p = str + (strLen - suffixLen);
    for (size_t i = 0; i < suffixLen; ++i) {
        if (std::tolower(static_cast<unsigned char>(p[i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

bool ContainsModuleBasename(const char *modulePath, const char *basename) {
    if (!modulePath || !basename) {
        return false;
    }
    if (EndsWithCaseInsensitive(modulePath, basename)) {
        const size_t pathLen = std::strlen(modulePath);
        const size_t baseLen = std::strlen(basename);
        if (pathLen == baseLen) {
            return true;
        }
        const char prev = modulePath[pathLen - baseLen - 1];
        if (prev == '/' || prev == '\\' || prev == ':') {
            return true;
        }
    }
    return false;
}

} // namespace

bool IsWiiUShellTitle() {
    const uint64_t tid = OSGetTitleID();

    // System Applets (HOME Menu, Friend List, Download Management, eShop, Browser, etc.)
    if ((tid >> 32) == 0x00050030ULL) {
        return true;
    }

    // Standard Wii U system applications
    static const SYSTEM_APP_ID kShellApps[] = {
            SYSTEM_APP_ID_WII_U_MENU,
            SYSTEM_APP_ID_SYSTEM_SETTINGS,
            SYSTEM_APP_ID_PARENTAL_CONTROLS,
            SYSTEM_APP_ID_USER_SETTINGS,
            SYSTEM_APP_ID_ACCOUNT_SETTINGS,
            SYSTEM_APP_ID_DAILY_LOG,
            SYSTEM_APP_ID_NOTIFICATIONS,
            SYSTEM_APP_ID_ELECTRONIC_MANUAL,
            SYSTEM_APP_ID_SOFTWARE_DATA_TRANSFER,
    };

    for (SYSTEM_APP_ID appId : kShellApps) {
        if (tid == _SYSGetSystemApplicationTitleId(appId)) {
            return true;
        }
    }

    // Aroma runs .wuhb homebrew titles under Mii Maker's or Health & Safety's Title ID.
    // Check the main RPX module name so genuine system apps stay enabled while
    // homebrew games (like HL2U) are treated as games when "Disable in games" is on.
    const bool isMiiMakerTid = (tid == _SYSGetSystemApplicationTitleId(SYSTEM_APP_ID_MII_MAKER));
    const bool isHealthTid   = (tid == _SYSGetSystemApplicationTitleId(SYSTEM_APP_ID_HEALTH_AND_SAFETY));

    if (isMiiMakerTid || isHealthTid) {
        char moduleName[256] = {};
        int32_t bufSize      = static_cast<int32_t>(sizeof(moduleName) - 1);
        if (OSDynLoad_GetModuleName(reinterpret_cast<OSDynLoad_Module>(-1), moduleName, &bufSize) == OS_DYNLOAD_OK) {
            moduleName[sizeof(moduleName) - 1] = '\0';
            if (isMiiMakerTid && ContainsModuleBasename(moduleName, "ffl_app.rpx")) {
                return true;
            }
            if (isHealthTid && ContainsModuleBasename(moduleName, "safe.rpx")) {
                return true;
            }
        }
        return false;
    }

    return false;
}
