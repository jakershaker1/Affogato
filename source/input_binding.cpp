#include "input_binding.h"

#include <padscore/wpad.h>

#include <cstdio>

uint32_t WiimoteBtnIdxToWpadBit(WiimoteButtonIdx idx, bool sidewaysDpad) {
    switch (idx) {
        case WIIMOTE_BTN_A:
            return WPAD_BUTTON_A;
        case WIIMOTE_BTN_B:
            return WPAD_BUTTON_B;
        case WIIMOTE_BTN_UP:
            return sidewaysDpad ? WPAD_BUTTON_RIGHT : WPAD_BUTTON_UP;
        case WIIMOTE_BTN_DOWN:
            return sidewaysDpad ? WPAD_BUTTON_LEFT : WPAD_BUTTON_DOWN;
        case WIIMOTE_BTN_LEFT:
            return sidewaysDpad ? WPAD_BUTTON_UP : WPAD_BUTTON_LEFT;
        case WIIMOTE_BTN_RIGHT:
            return sidewaysDpad ? WPAD_BUTTON_DOWN : WPAD_BUTTON_RIGHT;
        case WIIMOTE_BTN_PLUS:
            return WPAD_BUTTON_PLUS;
        case WIIMOTE_BTN_MINUS:
            return WPAD_BUTTON_MINUS;
        case WIIMOTE_BTN_HOME:
            return WPAD_BUTTON_HOME;
        case WIIMOTE_BTN_ONE:
            return WPAD_BUTTON_1;
        case WIIMOTE_BTN_TWO:
            return WPAD_BUTTON_2;
        default:
            return 0u;
    }
}

uint32_t WiimoteActionToWpadBit(WiimoteAction action, bool sidewaysDpad) {
    if (action == WIIMOTE_ACTION_NONE || action >= WIIMOTE_ACTION_COUNT) {
        return 0u;
    }
    return WiimoteBtnIdxToWpadBit(static_cast<WiimoteButtonIdx>(action - 1), sidewaysDpad);
}

const char *WiimoteButtonIdx_GetLabel(WiimoteButtonIdx idx) {
    switch (idx) {
        case WIIMOTE_BTN_A:
            return "A Button";
        case WIIMOTE_BTN_B:
            return "B Button";
        case WIIMOTE_BTN_UP:
            return "D-Pad Up";
        case WIIMOTE_BTN_DOWN:
            return "D-Pad Down";
        case WIIMOTE_BTN_LEFT:
            return "D-Pad Left";
        case WIIMOTE_BTN_RIGHT:
            return "D-Pad Right";
        case WIIMOTE_BTN_PLUS:
            return "+ (Plus)";
        case WIIMOTE_BTN_MINUS:
            return "- (Minus)";
        case WIIMOTE_BTN_HOME:
            return "HOME";
        case WIIMOTE_BTN_ONE:
            return "1 Button";
        case WIIMOTE_BTN_TWO:
            return "2 Button";
        default:
            return "Unknown";
    }
}

bool InputBinding_IsValid(InputBinding bind) {
    if (bind == BIND_NONE) {
        return true;
    }
    const uint16_t type = GetBindType(bind);
    const uint8_t  code = GetBindCode(bind);
    if (type == BIND_TYPE_KEY) {
        return code >= 0x04u && code <= 0xE7u;
    }
    if (type == BIND_TYPE_MOUSE_BTN) {
        return code < 8u;
    }
    if (type == BIND_TYPE_MOUSE_WHEEL) {
        return code <= 1u;
    }
    return false;
}

const char *InputBinding_GetName(InputBinding bind, char *buf, size_t bufSize) {
    if (!buf || bufSize == 0) {
        return "";
    }

    if (bind == BIND_NONE) {
        std::snprintf(buf, bufSize, "None");
        return buf;
    }

    const uint16_t type = GetBindType(bind);
    const uint8_t  code = GetBindCode(bind);

    if (type == BIND_TYPE_MOUSE_BTN) {
        static constexpr const char *kMouseBtnNames[8] = {
                "Left Click",
                "Right Click",
                "Middle Click",
                "Mouse Back",
                "Mouse Forward",
                "Mouse Btn 6",
                "Mouse Btn 7",
                "Mouse Btn 8",
        };
        std::snprintf(buf, bufSize, "%s", kMouseBtnNames[code & 0x07u]);
        return buf;
    }

    if (type == BIND_TYPE_MOUSE_WHEEL) {
        if (code == 0u) {
            std::snprintf(buf, bufSize, "Wheel Up");
        } else if (code == 1u) {
            std::snprintf(buf, bufSize, "Wheel Down");
        } else {
            std::snprintf(buf, bufSize, "Wheel 0x%02X", static_cast<unsigned>(code));
        }
        return buf;
    }

    if (type == BIND_TYPE_KEY) {
        if (code >= 0x04u && code <= 0x1Du) {
            std::snprintf(buf, bufSize, "Key %c", static_cast<char>('A' + (code - 0x04u)));
            return buf;
        }
        if (code >= 0x1Eu && code <= 0x26u) {
            std::snprintf(buf, bufSize, "Key %c", static_cast<char>('1' + (code - 0x1Eu)));
            return buf;
        }
        if (code >= 0x3Au && code <= 0x45u) {
            std::snprintf(buf, bufSize, "F%u", static_cast<unsigned>(1u + (code - 0x3Au)));
            return buf;
        }
        const char *name = nullptr;
        switch (code) {
            case 0x27: name = "Key 0"; break;
            case 0x28: name = "Enter"; break;
            case 0x29: name = "Escape"; break;
            case 0x2A: name = "Backspace"; break;
            case 0x2B: name = "Tab"; break;
            case 0x2C: name = "Space"; break;
            case 0x2D: name = "-"; break;
            case 0x2E: name = "="; break;
            case 0x2F: name = "["; break;
            case 0x30: name = "]"; break;
            case 0x31: name = "\\"; break;
            case 0x32: name = "Non-US #"; break;
            case 0x33: name = ";"; break;
            case 0x34: name = "'"; break;
            case 0x35: name = "`"; break;
            case 0x36: name = ","; break;
            case 0x37: name = "."; break;
            case 0x38: name = "/"; break;
            case 0x39: name = "Caps Lock"; break;
            case 0x46: name = "PrintScreen"; break;
            case 0x47: name = "Scroll Lock"; break;
            case 0x48: name = "Pause"; break;
            case 0x49: name = "Insert"; break;
            case 0x4A: name = "Home"; break;
            case 0x4B: name = "Page Up"; break;
            case 0x4C: name = "Delete"; break;
            case 0x4D: name = "End"; break;
            case 0x4E: name = "Page Down"; break;
            case 0x4F: name = "Right Arrow"; break;
            case 0x50: name = "Left Arrow"; break;
            case 0x51: name = "Down Arrow"; break;
            case 0x52: name = "Up Arrow"; break;
            case 0x53: name = "Num Lock"; break;
            case 0x54: name = "Numpad /"; break;
            case 0x55: name = "Numpad *"; break;
            case 0x56: name = "Numpad -"; break;
            case 0x57: name = "Numpad +"; break;
            case 0x58: name = "Numpad Enter"; break;
            case 0x59: name = "Numpad 1"; break;
            case 0x5A: name = "Numpad 2"; break;
            case 0x5B: name = "Numpad 3"; break;
            case 0x5C: name = "Numpad 4"; break;
            case 0x5D: name = "Numpad 5"; break;
            case 0x5E: name = "Numpad 6"; break;
            case 0x5F: name = "Numpad 7"; break;
            case 0x60: name = "Numpad 8"; break;
            case 0x61: name = "Numpad 9"; break;
            case 0x62: name = "Numpad 0"; break;
            case 0x63: name = "Numpad ."; break;
            case 0x64: name = "Non-US \\"; break;
            case 0x65: name = "Menu"; break;
            case 0xE0: name = "Left Ctrl"; break;
            case 0xE1: name = "Left Shift"; break;
            case 0xE2: name = "Left Alt"; break;
            case 0xE3: name = "Left Win"; break;
            case 0xE4: name = "Right Ctrl"; break;
            case 0xE5: name = "Right Shift"; break;
            case 0xE6: name = "Right Alt"; break;
            case 0xE7: name = "Right Win"; break;
            default: break;
        }
        if (name) {
            std::snprintf(buf, bufSize, "%s", name);
        } else {
            std::snprintf(buf, bufSize, "Key 0x%02X", static_cast<unsigned>(code));
        }
        return buf;
    }

    std::snprintf(buf, bufSize, "Bind 0x%04X", static_cast<unsigned>(bind));
    return buf;
}

InputBinding InputBinding_Cycle(InputBinding current, int delta) {
    static constexpr InputBinding kCycleBindings[] = {
            BIND_NONE,
            MakeMouseBtnBind(0),
            MakeMouseBtnBind(1),
            MakeMouseBtnBind(2),
            MakeMouseBtnBind(3),
            MakeMouseBtnBind(4),
            BIND_MOUSE_WHEEL_UP,
            BIND_MOUSE_WHEEL_DOWN,
            MakeKeyBind(0x52), // Up Arrow
            MakeKeyBind(0x51), // Down Arrow
            MakeKeyBind(0x50), // Left Arrow
            MakeKeyBind(0x4F), // Right Arrow
            MakeKeyBind(0x1A), // W
            MakeKeyBind(0x04), // A
            MakeKeyBind(0x16), // S
            MakeKeyBind(0x07), // D
            MakeKeyBind(0x28), // Enter
            MakeKeyBind(0x2C), // Space
            MakeKeyBind(0x29), // Escape
            MakeKeyBind(0x2A), // Backspace
            MakeKeyBind(0x2B), // Tab
            MakeKeyBind(0x4A), // Home
            MakeKeyBind(0x4B), // Page Up
            MakeKeyBind(0x4E), // Page Down
            MakeKeyBind(0x2E), // =
            MakeKeyBind(0x2D), // -
            MakeKeyBind(0x14), // Q
            MakeKeyBind(0x08), // E
            MakeKeyBind(0x1E), // 1
            MakeKeyBind(0x1F), // 2
            MakeKeyBind(0x3A), // F1
            MakeKeyBind(0x3B), // F2
            MakeKeyBind(0x3C), // F3
            MakeKeyBind(0x3D), // F4
            MakeKeyBind(0xE1), // Left Shift
            MakeKeyBind(0xE0), // Left Ctrl
            MakeKeyBind(0xE2), // Left Alt
            MakeKeyBind(0x58), // Numpad Enter
            MakeKeyBind(0x59), // Numpad 1
            MakeKeyBind(0x5A), // Numpad 2
    };
    constexpr int kCount = static_cast<int>(sizeof(kCycleBindings) / sizeof(kCycleBindings[0]));

    int idx = -1;
    for (int i = 0; i < kCount; ++i) {
        if (kCycleBindings[i] == current) {
            idx = i;
            break;
        }
    }

    if (idx < 0) {
        return (delta >= 0) ? kCycleBindings[0] : kCycleBindings[kCount - 1];
    }

    int next = (idx + delta) % kCount;
    if (next < 0) {
        next += kCount;
    }
    return kCycleBindings[next];
}
