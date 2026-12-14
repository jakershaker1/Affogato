#pragma once

#include <cstddef>
#include <cstdint>

using InputBinding = uint16_t;

constexpr InputBinding BIND_NONE             = 0x0000u;
constexpr InputBinding BIND_TYPE_MASK        = 0xFF00u;
constexpr InputBinding BIND_CODE_MASK        = 0x00FFu;
constexpr InputBinding BIND_TYPE_KEY         = 0x0100u;
constexpr InputBinding BIND_TYPE_MOUSE_BTN   = 0x0200u;
constexpr InputBinding BIND_TYPE_MOUSE_WHEEL = 0x0300u;

constexpr InputBinding BIND_MOUSE_WHEEL_UP   = 0x0300u;
constexpr InputBinding BIND_MOUSE_WHEEL_DOWN = 0x0301u;

constexpr inline InputBinding MakeKeyBind(uint8_t hidCode) {
    return static_cast<InputBinding>(BIND_TYPE_KEY | hidCode);
}

constexpr inline InputBinding MakeMouseBtnBind(uint8_t btnIndex) {
    return static_cast<InputBinding>(BIND_TYPE_MOUSE_BTN | (btnIndex & 0x07u));
}

constexpr inline uint16_t GetBindType(InputBinding bind) {
    return static_cast<uint16_t>(bind & BIND_TYPE_MASK);
}

constexpr inline uint8_t GetBindCode(InputBinding bind) {
    return static_cast<uint8_t>(bind & BIND_CODE_MASK);
}

enum WiimoteButtonIdx : uint8_t {
    WIIMOTE_BTN_A = 0,
    WIIMOTE_BTN_B,
    WIIMOTE_BTN_UP,
    WIIMOTE_BTN_DOWN,
    WIIMOTE_BTN_LEFT,
    WIIMOTE_BTN_RIGHT,
    WIIMOTE_BTN_PLUS,
    WIIMOTE_BTN_MINUS,
    WIIMOTE_BTN_HOME,
    WIIMOTE_BTN_ONE,
    WIIMOTE_BTN_TWO,
    WIIMOTE_BTN_COUNT
};

enum WiimoteAction : uint32_t {
    WIIMOTE_ACTION_NONE  = 0,
    WIIMOTE_ACTION_A     = 1,
    WIIMOTE_ACTION_B     = 2,
    WIIMOTE_ACTION_UP    = 3,
    WIIMOTE_ACTION_DOWN  = 4,
    WIIMOTE_ACTION_LEFT  = 5,
    WIIMOTE_ACTION_RIGHT = 6,
    WIIMOTE_ACTION_PLUS  = 7,
    WIIMOTE_ACTION_MINUS = 8,
    WIIMOTE_ACTION_HOME  = 9,
    WIIMOTE_ACTION_ONE   = 10,
    WIIMOTE_ACTION_TWO   = 11,
    WIIMOTE_ACTION_COUNT = 12
};

uint32_t     WiimoteBtnIdxToWpadBit(WiimoteButtonIdx idx, bool sidewaysDpad);
uint32_t     WiimoteActionToWpadBit(WiimoteAction action, bool sidewaysDpad);
const char  *WiimoteButtonIdx_GetLabel(WiimoteButtonIdx idx);
const char  *InputBinding_GetName(InputBinding bind, char *buf, size_t bufSize);
InputBinding InputBinding_Cycle(InputBinding current, int delta);
bool         InputBinding_IsValid(InputBinding bind);
