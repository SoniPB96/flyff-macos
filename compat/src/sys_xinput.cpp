// XInput (xinput1_4 / 1_3 / 9_1_0) over SDL3's gamepad API. Declarations: compat/ff_api_sys.h (xinput.h).
// Compiled with the game's flags (tools/cc.sh) plus SDL3's include path: `long` is int here, never write it.
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#pragma pop_macro("long")
#include "ff_api_sys.h"

namespace {
struct Pad {
    SDL_Gamepad* pad;
    SDL_JoystickID id;
    DWORD packet;          // dwPacketNumber: bumped whenever the reported state changes
    XINPUT_GAMEPAD last;
    XINPUT_VIBRATION vib;  // last XInputSetState, resent by XInputEnable(TRUE)
};
Pad s_pads[XUSER_MAX_COUNT];
bool s_enabled = true;
pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
struct Lock {
    Lock() { pthread_mutex_lock(&s_lock); }
    ~Lock() { pthread_mutex_unlock(&s_lock); }
};

// Opens SDL's gamepad subsystem on first use and keeps the user slots like Windows: a pad keeps its
// slot until it disconnects, a new pad takes the lowest free slot.
// ponytail: runs on every call (4 SDL_UpdateGamepads per frame when the game polls all slots); cheap
// next to a frame, throttle it if a profile ever says otherwise.
void refresh() {
    static bool ok = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    if (!ok) return;
    SDL_UpdateGamepads();
    for (Pad& p : s_pads)
        if (p.pad && !SDL_GamepadConnected(p.pad)) { SDL_CloseGamepad(p.pad); p = Pad(); }
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) {
        bool known = false;
        for (const Pad& p : s_pads) known = known || (p.pad && p.id == ids[i]);
        for (Pad& p : s_pads) {
            if (known) break;
            if (p.pad) continue;
            if ((p.pad = SDL_OpenGamepad(ids[i])) != NULL) p.id = ids[i];
            break;
        }
    }
    SDL_free(ids);
}
// NULL = not connected (or bad index, which the callers check first)
Pad* slot(DWORD user) {
    refresh();
    return s_pads[user].pad ? &s_pads[user] : NULL;
}
SHORT stick(SDL_Gamepad* g, SDL_GamepadAxis a, bool flip) { // SDL: +y is down; XInput: +y is up
    int v = SDL_GetGamepadAxis(g, a);
    if (flip) v = -v;
    return (SHORT)(v > 32767 ? 32767 : v);
}
BYTE trigger(SDL_Gamepad* g, SDL_GamepadAxis a) { // SDL 0..32767 -> 0..255
    int v = SDL_GetGamepadAxis(g, a);
    return (BYTE)(v > 0 ? v >> 7 : 0);
}
void readPad(SDL_Gamepad* g, XINPUT_GAMEPAD& out) {
    static const struct { SDL_GamepadButton b; WORD x; } kButtons[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_START, XINPUT_GAMEPAD_START}, {SDL_GAMEPAD_BUTTON_BACK, XINPUT_GAMEPAD_BACK},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER},
        {SDL_GAMEPAD_BUTTON_SOUTH, XINPUT_GAMEPAD_A}, {SDL_GAMEPAD_BUTTON_EAST, XINPUT_GAMEPAD_B},
        {SDL_GAMEPAD_BUTTON_WEST, XINPUT_GAMEPAD_X}, {SDL_GAMEPAD_BUTTON_NORTH, XINPUT_GAMEPAD_Y}};
    out = XINPUT_GAMEPAD();
    for (const auto& k : kButtons)
        if (SDL_GetGamepadButton(g, k.b)) out.wButtons |= k.x;
    out.bLeftTrigger = trigger(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    out.bRightTrigger = trigger(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    out.sThumbLX = stick(g, SDL_GAMEPAD_AXIS_LEFTX, false);
    out.sThumbLY = stick(g, SDL_GAMEPAD_AXIS_LEFTY, true);
    out.sThumbRX = stick(g, SDL_GAMEPAD_AXIS_RIGHTX, false);
    out.sThumbRY = stick(g, SDL_GAMEPAD_AXIS_RIGHTY, true);
}
// XInput vibration lasts until changed; SDL's rumble has a duration (SDL may cap it to about a minute).
void rumble(const Pad& p, bool on) {
    SDL_RumbleGamepad(p.pad, on ? p.vib.wLeftMotorSpeed : 0, on ? p.vib.wRightMotorSpeed : 0, on ? SDL_MAX_UINT32 : 0);
}
} // namespace

extern "C" {
DWORD WINAPI XInputGetState(DWORD user, XINPUT_STATE* state) {
    if (user >= XUSER_MAX_COUNT || !state) return ERROR_BAD_ARGUMENTS;
    Lock l;
    Pad* p = slot(user);
    if (!p) return ERROR_DEVICE_NOT_CONNECTED;
    XINPUT_GAMEPAD g = XINPUT_GAMEPAD();
    if (s_enabled) readPad(p->pad, g); // disabled: neutral state
    if (memcmp(&g, &p->last, sizeof g) != 0) { p->last = g; p->packet++; }
    state->dwPacketNumber = p->packet;
    state->Gamepad = g;
    return ERROR_SUCCESS;
}

DWORD WINAPI XInputSetState(DWORD user, XINPUT_VIBRATION* vibration) {
    if (user >= XUSER_MAX_COUNT || !vibration) return ERROR_BAD_ARGUMENTS;
    Lock l;
    Pad* p = slot(user);
    if (!p) return ERROR_DEVICE_NOT_CONNECTED;
    p->vib = *vibration;
    if (s_enabled) rumble(*p, true);
    return ERROR_SUCCESS; // also for pads without motors, like Windows
}

DWORD WINAPI XInputGetCapabilities(DWORD user, DWORD flags, XINPUT_CAPABILITIES* caps) {
    if (user >= XUSER_MAX_COUNT || !caps || (flags & ~XINPUT_FLAG_GAMEPAD)) return ERROR_BAD_ARGUMENTS;
    Lock l;
    Pad* p = slot(user);
    if (!p) return ERROR_DEVICE_NOT_CONNECTED;
    memset(caps, 0, sizeof(*caps));
    caps->Type = XINPUT_DEVTYPE_GAMEPAD;
    caps->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    if (SDL_GetGamepadConnectionState(p->pad) == SDL_JOYSTICK_CONNECTION_WIRELESS) caps->Flags |= XINPUT_CAPS_WIRELESS;
    caps->Gamepad.wButtons = 0xF3FF; // every button XInput reports
    caps->Gamepad.bLeftTrigger = caps->Gamepad.bRightTrigger = 0xFF;
    caps->Gamepad.sThumbLX = caps->Gamepad.sThumbLY = caps->Gamepad.sThumbRX = caps->Gamepad.sThumbRY = (SHORT)0xFFC0;
    if (SDL_GetBooleanProperty(SDL_GetGamepadProperties(p->pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false))
        caps->Vibration.wLeftMotorSpeed = caps->Vibration.wRightMotorSpeed = 0xFFFF;
    return ERROR_SUCCESS;
}

void WINAPI XInputEnable(BOOL enable) {
    Lock l;
    s_enabled = enable != FALSE;
    for (const Pad& p : s_pads)
        if (p.pad) rumble(p, s_enabled);
}

DWORD WINAPI XInputGetBatteryInformation(DWORD user, BYTE devType, XINPUT_BATTERY_INFORMATION* info) {
    if (user >= XUSER_MAX_COUNT || !info) return ERROR_BAD_ARGUMENTS;
    Lock l;
    Pad* p = slot(user);
    if (!p) return ERROR_DEVICE_NOT_CONNECTED;
    info->BatteryType = BATTERY_TYPE_DISCONNECTED; // no headsets
    info->BatteryLevel = BATTERY_LEVEL_EMPTY;
    if (devType != BATTERY_DEVTYPE_GAMEPAD) return ERROR_SUCCESS;
    int pct = -1;
    switch (SDL_GetGamepadPowerInfo(p->pad, &pct)) {
    case SDL_POWERSTATE_NO_BATTERY:
        info->BatteryType = BATTERY_TYPE_WIRED;
        info->BatteryLevel = BATTERY_LEVEL_FULL;
        break;
    case SDL_POWERSTATE_ON_BATTERY:
    case SDL_POWERSTATE_CHARGING:
    case SDL_POWERSTATE_CHARGED:
        info->BatteryType = BATTERY_TYPE_UNKNOWN; // SDL does not know the chemistry
        info->BatteryLevel = pct < 0 ? BATTERY_LEVEL_MEDIUM : pct >= 70 ? BATTERY_LEVEL_FULL
                           : pct >= 40 ? BATTERY_LEVEL_MEDIUM : pct >= 10 ? BATTERY_LEVEL_LOW : BATTERY_LEVEL_EMPTY;
        break;
    default:
        info->BatteryType = BATTERY_TYPE_UNKNOWN;
        info->BatteryLevel = BATTERY_LEVEL_FULL;
        break;
    }
    return ERROR_SUCCESS;
}
} // extern "C"
