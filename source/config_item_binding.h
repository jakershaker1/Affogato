#pragma once

#include "input_binding.h"

#include <wups/config.h>

struct ConfigItemBinding;

using BindingValueChangedCallback = void (*)(ConfigItemBinding *item, InputBinding newValue);
using ConfigActionCallback        = void (*)();

struct ConfigItemBinding {
    WUPSConfigItemHandle        handle;
    char                       *identifier;
    InputBinding                defaultValue;
    InputBinding                value;
    InputBinding                valueAtCreation;
    bool                        capturing;
    int64_t                     captureStartTicks;
    BindingValueChangedCallback valueChangedCallback;
};

WUPSConfigAPIStatus AffogatoConfigItemBinding_AddToCategory(
        WUPSConfigCategoryHandle cat,
        const char *identifier,
        const char *displayName,
        InputBinding defaultValue,
        InputBinding currentValue,
        BindingValueChangedCallback callback);

WUPSConfigAPIStatus AffogatoConfigItemAction_AddToCategory(
        WUPSConfigCategoryHandle cat,
        const char *displayName,
        ConfigActionCallback callback);
