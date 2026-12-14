#include "config_item_binding.h"

#include "usb_input.h"

#include <coreinit/time.h>
#include <wups/config_api.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

// ---------------------------------------------------------------------------
// Interactive Binding Config Item
// ---------------------------------------------------------------------------

int32_t Binding_GetCurrentValueDisplay(void *context, char *outBuf, int32_t outSize) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    char  nameBuf[48];
    InputBinding_GetName(item->value, nameBuf, sizeof(nameBuf));
    std::snprintf(outBuf, outSize, "  %s", nameBuf);
    return 0;
}

int32_t Binding_GetCurrentValueSelectedDisplay(void *context, char *outBuf, int32_t outSize) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    if (item->capturing) {
        std::snprintf(outBuf, outSize, "<Press key/mouse... (B/6s cancel)>");
        return 0;
    }
    char nameBuf[48];
    InputBinding_GetName(item->value, nameBuf, sizeof(nameBuf));
    std::snprintf(outBuf, outSize, "[A:Bind Y:Clear] < %s >", nameBuf);
    return 0;
}

void Binding_OnSelected(void *context, bool isSelected) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    if (!isSelected && item->capturing) {
        item->capturing = false;
        UsbInput_SetCaptureMode(false);
    }
}

void Binding_RestoreDefault(void *context) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    if (item->capturing) {
        item->capturing = false;
        UsbInput_SetCaptureMode(false);
    }
    item->value = item->defaultValue;
}

bool Binding_IsMovementAllowed(void *context) {
    const auto *item = static_cast<const ConfigItemBinding *>(context);
    return !item->capturing;
}

void Binding_OnCloseCallback(void *context) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    if (item->capturing) {
        item->capturing = false;
        UsbInput_SetCaptureMode(false);
    }
    if (item->valueAtCreation != item->value && item->valueChangedCallback != nullptr) {
        item->valueChangedCallback(item, item->value);
    }
}

void Binding_OnInput(void *context, WUPSConfigSimplePadData input) {
    auto *item = static_cast<ConfigItemBinding *>(context);
    if (item->capturing) {
        const OSTime elapsed = OSGetSystemTime() - static_cast<OSTime>(item->captureStartTicks);
        if ((input.buttons_d & WUPS_CONFIG_BUTTON_B) ||
            elapsed > static_cast<OSTime>(OSSecondsToTicks(6))) {
            item->capturing = false;
            UsbInput_SetCaptureMode(false);
            return;
        }
        InputBinding captured = BIND_NONE;
        if (UsbInput_TryCaptureNext(captured)) {
            item->value     = captured;
            item->capturing = false;
            UsbInput_SetCaptureMode(false);
        }
        return;
    }

    if (input.buttons_d & WUPS_CONFIG_BUTTON_A) {
        item->capturing         = true;
        item->captureStartTicks = static_cast<int64_t>(OSGetSystemTime());
        UsbInput_SetCaptureMode(true);
    } else if (input.buttons_d & WUPS_CONFIG_BUTTON_Y) {
        item->value = BIND_NONE;
    } else if (input.buttons_d & WUPS_CONFIG_BUTTON_LEFT) {
        item->value = InputBinding_Cycle(item->value, -1);
    } else if (input.buttons_d & WUPS_CONFIG_BUTTON_RIGHT) {
        item->value = InputBinding_Cycle(item->value, +1);
    }
}

void Binding_Cleanup(ConfigItemBinding *item) {
    if (!item) {
        return;
    }
    if (item->capturing) {
        item->capturing = false;
        UsbInput_SetCaptureMode(false);
    }
    std::free(item->identifier);
    std::free(item);
}

void Binding_OnDelete(void *context) {
    Binding_Cleanup(static_cast<ConfigItemBinding *>(context));
}

// ---------------------------------------------------------------------------
// One-press Action Config Item (e.g., Reset All Mappings)
// ---------------------------------------------------------------------------

struct ConfigItemAction {
    WUPSConfigItemHandle handle;
    bool                 triggered;
    ConfigActionCallback callback;
};

int32_t Action_GetCurrentValueDisplay(void *context, char *outBuf, int32_t outSize) {
    const auto *item = static_cast<const ConfigItemAction *>(context);
    std::snprintf(outBuf, outSize, item->triggered ? "  Reset! Reopen menu" : "  Press A to Reset");
    return 0;
}

int32_t Action_GetCurrentValueSelectedDisplay(void *context, char *outBuf, int32_t outSize) {
    const auto *item = static_cast<const ConfigItemAction *>(context);
    std::snprintf(outBuf, outSize, item->triggered ? "  Reset! Reopen menu" : "  [Press A to Reset]");
    return 0;
}

void Action_OnInput(void *context, WUPSConfigSimplePadData input) {
    auto *item = static_cast<ConfigItemAction *>(context);
    if ((input.buttons_d & WUPS_CONFIG_BUTTON_A) && !item->triggered) {
        item->triggered = true;
        if (item->callback) {
            item->callback();
        }
    }
}

void Action_OnDelete(void *context) {
    std::free(context);
}

} // namespace

WUPSConfigAPIStatus AffogatoConfigItemBinding_AddToCategory(
        WUPSConfigCategoryHandle cat,
        const char *identifier,
        const char *displayName,
        InputBinding defaultValue,
        InputBinding currentValue,
        BindingValueChangedCallback callback) {
    if (!displayName) {
        return WUPSCONFIG_API_RESULT_INVALID_ARGUMENT;
    }

    auto *item = static_cast<ConfigItemBinding *>(std::calloc(1, sizeof(ConfigItemBinding)));
    if (!item) {
        return WUPSCONFIG_API_RESULT_OUT_OF_MEMORY;
    }

    if (identifier) {
        item->identifier = strdup(identifier);
        if (!item->identifier) {
            std::free(item);
            return WUPSCONFIG_API_RESULT_OUT_OF_MEMORY;
        }
    }

    item->defaultValue         = defaultValue;
    item->value                = currentValue;
    item->valueAtCreation      = currentValue;
    item->capturing            = false;
    item->captureStartTicks    = 0;
    item->valueChangedCallback = callback;

    WUPSConfigAPIItemCallbacksV2 callbacks = {
            .getCurrentValueDisplay         = &Binding_GetCurrentValueDisplay,
            .getCurrentValueSelectedDisplay = &Binding_GetCurrentValueSelectedDisplay,
            .onSelected                     = &Binding_OnSelected,
            .restoreDefault                 = &Binding_RestoreDefault,
            .isMovementAllowed              = &Binding_IsMovementAllowed,
            .onCloseCallback                = &Binding_OnCloseCallback,
            .onInput                        = &Binding_OnInput,
            .onInputEx                      = nullptr,
            .onDelete                       = &Binding_OnDelete,
    };

    WUPSConfigAPIItemOptionsV2 options = {
            .displayName = displayName,
            .context     = item,
            .callbacks   = callbacks,
    };

    WUPSConfigAPIStatus err = WUPSConfigAPI_Item_Create(options, &item->handle);
    if (err != WUPSCONFIG_API_RESULT_SUCCESS) {
        Binding_Cleanup(item);
        return err;
    }

    err = WUPSConfigAPI_Category_AddItem(cat, item->handle);
    if (err != WUPSCONFIG_API_RESULT_SUCCESS) {
        WUPSConfigAPI_Item_Destroy(item->handle);
        return err;
    }

    return WUPSCONFIG_API_RESULT_SUCCESS;
}

WUPSConfigAPIStatus AffogatoConfigItemAction_AddToCategory(
        WUPSConfigCategoryHandle cat,
        const char *displayName,
        ConfigActionCallback callback) {
    if (!displayName) {
        return WUPSCONFIG_API_RESULT_INVALID_ARGUMENT;
    }

    auto *item = static_cast<ConfigItemAction *>(std::calloc(1, sizeof(ConfigItemAction)));
    if (!item) {
        return WUPSCONFIG_API_RESULT_OUT_OF_MEMORY;
    }
    item->triggered = false;
    item->callback  = callback;

    WUPSConfigAPIItemCallbacksV2 callbacks = {
            .getCurrentValueDisplay         = &Action_GetCurrentValueDisplay,
            .getCurrentValueSelectedDisplay = &Action_GetCurrentValueSelectedDisplay,
            .onSelected                     = nullptr,
            .restoreDefault                 = nullptr,
            .isMovementAllowed              = nullptr,
            .onCloseCallback                = nullptr,
            .onInput                        = &Action_OnInput,
            .onInputEx                      = nullptr,
            .onDelete                       = &Action_OnDelete,
    };

    WUPSConfigAPIItemOptionsV2 options = {
            .displayName = displayName,
            .context     = item,
            .callbacks   = callbacks,
    };

    WUPSConfigAPIStatus err = WUPSConfigAPI_Item_Create(options, &item->handle);
    if (err != WUPSCONFIG_API_RESULT_SUCCESS) {
        std::free(item);
        return err;
    }

    err = WUPSConfigAPI_Category_AddItem(cat, item->handle);
    if (err != WUPSCONFIG_API_RESULT_SUCCESS) {
        WUPSConfigAPI_Item_Destroy(item->handle);
        return err;
    }

    return WUPSCONFIG_API_RESULT_SUCCESS;
}
