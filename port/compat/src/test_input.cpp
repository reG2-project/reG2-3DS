// Test tools driven by environment variables, for runs nobody watches:
//   GTA2_INPUT=<frame>:<key>[:<frames held>],...   SDL key names ("Return", "Down", "Escape", "A"),
//                                                   "Alt+" or "Shift+" for a modifier ("Alt+Return"),
//                                                   "Comma" for the "," key,
//                                                   "pad.<button>" or "pad.<axis>+/-" for a virtual
//                                                   gamepad ("pad.a", "pad.dpup", "pad.leftx-", or
//                                                   "pad.rightx=0.5" for part of an axis' range;
//                                                   "pad2." for a second one, the first then idle),
//                                                   or the mouse: "mouse.<x>x<y>" moves it to that
//                                                   window position, "mouse.left" and "mouse.right"
//                                                   click, "mouse.wheelup" and "mouse.wheeldown" turn
//                                                   the wheel one notch; "focus.lost" and "focus.gained"
//                                                   for the window's keyboard focus, as with Alt+Tab
//   GTA2_EXIT_AT=<frame>                            quit at that frame
//   GTA2_TEST_AT=<frame>:<x>:<y>[:<degrees>],...     the player (or his vehicle, turned) moved to that block point
//   GTA2_TEST_BOOM=<frame>:<cars>[:<spacing>]        cars around the player set burning and blown up in turn
//   GTA2_TEST_WANTED=<frame>:<stars>                 the player's wanted level kept at least that high from then on
//   GTA2_TEST_TRAIN=<frame>[:<steps>[:<train>]]     the player into the city's first train (or that one) at its
//                                                   next stop, quit after that many steps riding
//   GTA2_TEST_PAD=<vendor>:<product>                the virtual gamepads' USB ids in hex, for a make's
//                                                   type and button labels ("54c:ce6" a DualSense)
// Frames count Vid_FlipBuffers calls, but logic steps while the game runs (port_FrameCount), so the same
// script presses the same keys on the same game step at any frame rate.
#include "port_platform.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace
{
struct KeyEvent
{
    unsigned mFrame;
    SDL_Scancode mScancode;
    SDL_Keymod mMod;
    bool mDown;
    int mPadButton; // -1: keyboard
    int mPadAxis;   // -1: not an axis
    Sint16 mAxisValue;
    Uint32 mMouseEvent; // the mouse or focus event, 0 for a key or the pad
    float mX;           // motion: the position; button: which; wheel: the notches
    float mY;
    int mPad = 0;
};

SDL_Joystick* sPads[2];

// The virtual gamepads exist before the game enumerates its DirectInput devices.
void AttachPad(int pad)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = pad ? "GTA2 test pad 2" : "GTA2 test pad";
    unsigned vendor = 0;
    unsigned product = 0;
    if (const char* pIds = getenv("GTA2_TEST_PAD"))
    {
        if (sscanf(pIds, "%x:%x", &vendor, &product) == 2)
        {
            desc.vendor_id = static_cast<Uint16>(vendor);
            desc.product_id = static_cast<Uint16>(product);
        }
    }
    SDL_setenv_unsafe("GTA2_GAMEPAD", "GTA2 test pad", 1);
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    sPads[pad] = id ? SDL_OpenJoystick(id) : NULL;
    if (!sPads[pad])
    {
        SDL_Log("GTA2_INPUT: no virtual gamepad: %s", SDL_GetError());
    }
}

std::vector<KeyEvent>& Events()
{
    static std::vector<KeyEvent> sEvents;
    return sEvents;
}

unsigned sExitAt;
unsigned sCarAt;
unsigned sWantedAt;
int sWantedStars;
int sCarModel;
float sCarDx = 1.5f;
float sCarDy;
unsigned sBoomAt;
int sBoomCars;
float sBoomSpacing = 1.2f;
unsigned sTrainAt;
unsigned sTrainSteps;
int sTrainIndex;
unsigned sTrainRideEnd;
int sTrainState;
struct Move
{
    unsigned mFrame;
    float mX;
    float mY;
    float mDegrees;
};
std::vector<Move> sMoves;

void Load()
{
    if (const char* exitAt = getenv("GTA2_EXIT_AT"))
    {
        sExitAt = (unsigned)atoi(exitAt);
    }
    if (const char* car = getenv("GTA2_TEST_CAR"))
    {
        sscanf(car, "%u:%d:%f:%f", &sCarAt, &sCarModel, &sCarDx, &sCarDy);
    }
    if (const char* boom = getenv("GTA2_TEST_BOOM"))
    {
        sscanf(boom, "%u:%d:%f", &sBoomAt, &sBoomCars, &sBoomSpacing);
    }
    if (const char* wanted = getenv("GTA2_TEST_WANTED"))
    {
        sscanf(wanted, "%u:%d", &sWantedAt, &sWantedStars);
    }
    if (const char* train = getenv("GTA2_TEST_TRAIN"))
    {
        sscanf(train, "%u:%u:%d", &sTrainAt, &sTrainSteps, &sTrainIndex);
    }
    for (const char* at = getenv("GTA2_TEST_AT"); at && *at; at = strchr(at, ',') ? strchr(at, ',') + 1 : "")
    {
        Move m = {};
        if (sscanf(at, "%u:%f:%f:%f", &m.mFrame, &m.mX, &m.mY, &m.mDegrees) >= 3)
        {
            sMoves.push_back(m);
        }
    }
    const char* spec = getenv("GTA2_INPUT");
    if (!spec)
    {
        return;
    }
    std::string s(spec);
    size_t pos = 0;
    while (pos < s.size())
    {
        size_t end = s.find(',', pos);
        if (end == std::string::npos)
        {
            end = s.size();
        }
        const std::string item = s.substr(pos, end - pos);
        pos = end + 1;
        const size_t c1 = item.find(':');
        if (c1 == std::string::npos)
        {
            continue;
        }
        const size_t c2 = item.find(':', c1 + 1);
        const unsigned frame = (unsigned)atoi(item.c_str());
        std::string key = item.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
        SDL_Keymod mod = SDL_KMOD_NONE;
        if (key.compare(0, 4, "Alt+") == 0)
        {
            mod = SDL_KMOD_LALT;
            key = key.substr(4);
        }
        else if (key.compare(0, 6, "Shift+") == 0)
        {
            mod = SDL_KMOD_LSHIFT;
            key = key.substr(6);
        }
        const unsigned held = c2 == std::string::npos ? 2 : (unsigned)atoi(item.c_str() + c2 + 1);
        if (key == "focus.lost" || key == "focus.gained")
        {
            const Uint32 type = key == "focus.lost" ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED;
            Events().push_back(KeyEvent{frame, SDL_SCANCODE_UNKNOWN, mod, true, -1, -1, 0, type, 0, 0});
            continue;
        }
        if (key.compare(0, 6, "mouse.") == 0)
        {
            const std::string name = key.substr(6);
            const KeyEvent mouse = {frame, SDL_SCANCODE_UNKNOWN, mod, true, -1, -1, 0, 0, 0, 0};
            KeyEvent e = mouse;
            if (name == "left" || name == "right")
            {
                e.mMouseEvent = SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.mX = name == "left" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
                Events().push_back(e);
                e.mFrame = frame + held;
                e.mDown = false;
                e.mMouseEvent = SDL_EVENT_MOUSE_BUTTON_UP;
            }
            else if (name == "wheelup" || name == "wheeldown")
            {
                e.mMouseEvent = SDL_EVENT_MOUSE_WHEEL;
                e.mX = name == "wheelup" ? 1.0f : -1.0f;
            }
            else if (sscanf(name.c_str(), "%fx%f", &e.mX, &e.mY) == 2)
            {
                e.mMouseEvent = SDL_EVENT_MOUSE_MOTION;
            }
            else
            {
                SDL_Log("GTA2_INPUT: unknown mouse input %s", key.c_str());
                continue;
            }
            Events().push_back(e);
            continue;
        }
        const int pad = key.compare(0, 5, "pad2.") == 0 ? 1 : 0;
        if (key.compare(0, 4, "pad.") == 0 || pad)
        {
            std::string name = key.substr(pad ? 5 : 4);
            int axis = -1;
            Sint16 value = 0;
            Sint16 rest = 0;
            int button = -1;
            const size_t equals = name.find('=');
            if (equals != std::string::npos)
            {
                value = static_cast<Sint16>(atof(name.c_str() + equals + 1) * 32767.0);
                name.resize(equals);
                axis = SDL_GetGamepadAxisFromString(name.c_str());
            }
            else if (!name.empty() && (name.back() == '+' || name.back() == '-'))
            {
                value = name.back() == '+' ? 32767 : -32768;
                name.pop_back();
                axis = SDL_GetGamepadAxisFromString(name.c_str());
            }
            else
            {
                button = SDL_GetGamepadButtonFromString(name.c_str());
            }
            if (axis < 0 && button < 0)
            {
                SDL_Log("GTA2_INPUT: unknown pad input %s", key.c_str());
                continue;
            }
            // SDL reads a virtual trigger's whole range, -32768 to 32767, as 0 to 32767.
            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
            {
                value = static_cast<Sint16>(value * 2 - 32767 > -32768 ? value * 2 - 32767 : -32768);
                rest = -32768;
            }
            for (int i = 0; i <= pad; i++)
            {
                if (!sPads[i])
                {
                    AttachPad(i);
                }
            }
            Events().push_back(KeyEvent{frame, SDL_SCANCODE_UNKNOWN, mod, true, button, axis, value, 0, 0, 0, pad});
            Events().push_back(KeyEvent{frame + held, SDL_SCANCODE_UNKNOWN, mod, false, button, axis, rest, 0, 0, 0, pad});
            continue;
        }
        const SDL_Scancode sc = key == "Comma" ? SDL_SCANCODE_COMMA : SDL_GetScancodeFromName(key.c_str()); // "," separates
        if (sc == SDL_SCANCODE_UNKNOWN)
        {
            SDL_Log("GTA2_INPUT: unknown key %s", key.c_str());
            continue;
        }
        Events().push_back(KeyEvent{frame, sc, mod, true, -1, -1, 0, 0, 0, 0});
        Events().push_back(KeyEvent{frame + held, sc, mod, false, -1, -1, 0, 0, 0, 0});
    }
}
float sMouseX;
float sMouseY;

void InjectMouse(const KeyEvent& event)
{
    SDL_Event e = {};
    e.type = event.mMouseEvent;
    SDL_Window* pWindow = port_MainSDLWindow();
    const SDL_WindowID window = pWindow ? SDL_GetWindowID(pWindow) : 0;
    switch (event.mMouseEvent)
    {
        case SDL_EVENT_MOUSE_MOTION:
            e.motion.windowID = window;
            e.motion.x = event.mX;
            e.motion.y = event.mY;
            e.motion.xrel = event.mX - sMouseX;
            e.motion.yrel = event.mY - sMouseY;
            sMouseX = event.mX;
            sMouseY = event.mY;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            e.wheel.windowID = window;
            e.wheel.y = event.mX;
            e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
            e.wheel.mouse_x = sMouseX;
            e.wheel.mouse_y = sMouseY;
            break;
        default:
            e.button.windowID = window;
            e.button.button = static_cast<Uint8>(event.mX);
            e.button.down = event.mDown;
            e.button.clicks = 1;
            e.button.x = sMouseX;
            e.button.y = sMouseY;
            break;
    }
    SDL_PushEvent(&e);
}
} // namespace

void port_InitTestInput()
{
    Load();
}

void port_InjectTestInput(unsigned frame)
{
    for (auto it = Events().begin(); it != Events().end();)
    {
        if (it->mFrame > frame)
        {
            ++it;
            continue;
        }
        if (it->mMouseEvent == SDL_EVENT_WINDOW_FOCUS_LOST || it->mMouseEvent == SDL_EVENT_WINDOW_FOCUS_GAINED)
        {
            SDL_Event e = {};
            e.type = it->mMouseEvent;
            SDL_Window* pWindow = port_MainSDLWindow();
            e.window.windowID = pWindow ? SDL_GetWindowID(pWindow) : 0;
            SDL_PushEvent(&e);
            SDL_Log("test input: frame %u focus %s", frame, it->mMouseEvent == SDL_EVENT_WINDOW_FOCUS_LOST ? "lost" : "gained");
            it = Events().erase(it);
            continue;
        }
        if (it->mMouseEvent)
        {
            InjectMouse(*it);
            SDL_Log("test input: frame %u mouse %u %g %g", frame, it->mMouseEvent, it->mX, it->mY);
            it = Events().erase(it);
            continue;
        }
        if (it->mPadAxis >= 0 || it->mPadButton >= 0)
        {
            if (it->mPadAxis >= 0)
            {
                SDL_SetJoystickVirtualAxis(sPads[it->mPad], it->mPadAxis, it->mAxisValue);
            }
            else
            {
                SDL_SetJoystickVirtualButton(sPads[it->mPad], it->mPadButton, it->mDown);
            }
            SDL_Log("test input: frame %u pad%d %d/%d %s", frame, it->mPad + 1, it->mPadButton, it->mPadAxis,
                    it->mDown ? "down" : "up");
            it = Events().erase(it);
            continue;
        }
        SDL_Event e = {};
        e.type = it->mDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = it->mScancode;
        e.key.key = SDL_GetKeyFromScancode(it->mScancode, SDL_KMOD_NONE, false);
        e.key.mod = it->mMod;
        e.key.down = it->mDown;
        SDL_PushEvent(&e);
        SDL_Log("test input: frame %u %s %s", frame, SDL_GetScancodeName(it->mScancode), it->mDown ? "down" : "up");
        it = Events().erase(it);
    }
    if (sCarAt && frame >= sCarAt && port_GameRunning())
    {
        sCarAt = 0;
        port_TestCar(sCarModel, sCarDx, sCarDy);
        SDL_Log("test input: frame %u car %d", frame, sCarModel);
    }
    if (sBoomAt && frame >= sBoomAt && port_GameRunning())
    {
        const int left = port_TestBoom(frame - sBoomAt, sBoomCars, sBoomSpacing);
        if (frame == sBoomAt || !left)
        {
            SDL_Log("test input: frame %u boom, %d cars", frame, left);
        }
        sBoomAt = left ? sBoomAt : 0;
    }
    if (sWantedAt && frame >= sWantedAt && port_GameRunning())
    {
        port_TestWanted(sWantedStars);
    }
    if (sTrainAt && frame >= sTrainAt && port_GameRunning())
    {
        const int state = port_TestTrain(sTrainIndex);
        if (state != sTrainState)
        {
            static const char* const kStates[] = {"no train", "waiting", "boarding", "riding"};
            SDL_Log("test input: frame %u train %s", frame, kStates[state]);
            sTrainRideEnd = state == 3 && !sTrainRideEnd && sTrainSteps ? frame + sTrainSteps : sTrainRideEnd;
            sTrainState = state;
        }
        if (sTrainRideEnd && frame >= sTrainRideEnd)
        {
            SDL_Log("test input: frame %u train ride over, quitting", frame);
            sTrainAt = 0;
            SDL_Event e = {};
            e.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&e);
        }
    }
    for (auto it = sMoves.begin(); it != sMoves.end() && port_GameRunning();)
    {
        if (frame < it->mFrame)
        {
            ++it;
            continue;
        }
        const char* pWhat = port_TestTeleport(it->mX, it->mY, it->mDegrees);
        SDL_Log("test input: frame %u %s at %g %g heading %g", frame, pWhat, it->mX, it->mY, it->mDegrees);
        it = sMoves.erase(it);
    }
    if (sExitAt && frame >= sExitAt)
    {
        sExitAt = 0;
        SDL_Event e = {};
        e.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&e);
    }
}
