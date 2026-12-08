// Links between the Win32 compat layer, the input layer and the renderer.
#pragma once

#include <windows.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string>

// Resolves a game path to the host file system; out must hold PATH_MAX bytes.
const char* port_resolve_path(const char* path, char* out);

// The log (log.cpp): SDL's log lines, in memory until port_WriteLog writes them to reG2.log.
void port_StartLog(int argc, char** argv);
const char* port_WriteLog(); // the log's UTF-8 path, empty if it could not be written
std::string port_WithLogPath(const char* text); // text and, after it, the written log's path
void port_LogWrite(const char* text, size_t size); // to the written log, without allocating
void port_LogExit(int code);

SDL_Window* port_GetSDLWindow(HWND h);
// Alt+Enter pressed or repeated: it switches full screen, and is no key press for the game or the menus.
bool port_IsAltEnter(const SDL_Event& e);
void port_SetFullscreen(HWND h, bool fullscreen);
SDL_Window* port_MainSDLWindow();

// The player's window size (gta2_registry.ini), and the game resolution: the window's or, in full
// screen, the desktop's.
void port_GetWindowSize(int* pW, int* pH);
void port_SaveWindowSize(int w, int h);
void port_UpdateGameResolution();

// Test frames so far: Vid_FlipBuffers calls, except that while the game runs its logic steps count
// instead of its frames, so scripted tests do the same at any frame rate.
unsigned port_FrameCount();

// The full screen mode chosen in the settings, NULL for the desktop's.
const SDL_DisplayMode* port_FullscreenMode();

// In game, the event pump: left out of the PeekMessageA after each frame loop action, done before a step's inputs.
void port_SkipNextPump();
void port_PumpForStep();
// GTA2_SPEED (the game's clock that many times faster) and GTA2_HEADLESS (no window content, sound or gamepads).
double port_ClockSpeed();
bool port_Headless();
// Message boxes only logged (GTA2_NO_MESSAGEBOX).
bool port_NoMessageBox();

// The registry (registry.cpp): a count that changes with every value written or deleted, for readers that cache values.
unsigned port_RegistryGeneration();
// Writes the changes a menu holds back now, as when the app goes to the background and may be ended there.
void port_FlushRegistry();

// Scripted key presses and exit (GTA2_INPUT, GTA2_EXIT_AT), checked as the message loop pumps.
void port_InitTestInput();
void port_InjectTestInput(unsigned frame);

// The gamepad (pad.cpp). Pad binding codes: 0 to 11 the buttons (A, B, X, Y, LB, RB, Back, Start,
// left and right stick press, LT, RT), then the four directions of the stick and d-pad.
enum
{
    kPadLeft = 224,
    kPadRight = 225,
    kPadUp = 226,
    kPadDown = 227,
};
// Second key binding codes: a DIK code, or kMouseCode plus an SDL mouse button, or a wheel notch; 0 none.
enum
{
    kMouseCode = 0x100,
    kWheelUpCode = 0x110,
    kWheelDownCode = 0x111,
};
void port_OpenGamepad();
bool port_PadMode(); // the gamepad gave the last input
SDL_Gamepad* port_ActivePad(); // the last pad to give an input, NULL without one
// Shakes the active pad, low and high its two motors from 0 to 1, unless a stronger shake plays; port_UpdatePad stops
// it once port_RumbleAllowed is false (rumble.cpp: a pause, a menu, VIBRATION off).
void port_Rumble(float low, float high, int ms);
void port_StopRumble();
bool port_RumbleAllowed();
bool port_MouseMode(); // the mouse gave the last input
int port_GetPadBinding(int control);
void port_SetPadBinding(int control, int code);
int port_DefaultPadBinding(int control);
int port_GetAltBinding(int control);
void port_SetAltBinding(int control, int code);
int port_DefaultAltBinding(int control);
// In game, a second key (and no control's key) reaches the game only as its control's key: the game reads
// one key event per step.
bool port_AltKeyInGame(DWORD dik);
// The layout's letter on the key at that DIK code's position (dinput.cpp), 0 if not a letter.
int port_KeyLetter(int dik);
// The same, or the key's printable ASCII character if it is not a letter (',' for DIK_M on AZERTY), 0 if none.
int port_KeyChar(int dik);
// The character a key's last press typed, in the system's keyboard layout with shift (Latin-1, 0 none), for the
// chat line (Hud.cpp): the game's tables (data/keyboard) are per key without shift, so a '/' behind shift never came
unsigned short port_TypedChar(int dik);
void port_CaptureStart(); // then the next key (DIK or mouse code) or pad code pressed, -1 until then
int port_CapturedKey();
int port_CapturedPad();
void port_AddPadMenuKeys(BYTE* pKeys);
void port_PadEvent(const SDL_Event& e);
void port_UpdatePad();
// TWIN STICK on foot: the left stick, d-pad and movement second keys as a move, the right stick as an aim,
// both screen-relative, y down, 0 within the dead zones. True if the mouse aims (it was used after the pad).
bool port_TwinStickInput(float* pMoveX, float* pMoveY, float* pAimX, float* pAimY);
// The console controls (pad.cpp): R, L or ZR held on foot keeps the player's facing; the d-pad's left and right
// turn a roof gun, positive to the left (as SPECIAL with LEFT), 0 when nothing turns it.
bool port_HoldFacing();
int port_TurretInput();
// AIM CAMERA looks further: left Shift, R3 unless a control is bound to it, or LT on foot (pad.cpp).
bool port_LookFurther();

// The mouse for the menus (mouse.cpp): the position in the game's frame and the clicks and wheel
// notches since the last call, true if it moved; what the frame leaves is dropped at its end.
void port_MouseEvent(const SDL_Event& e);
bool port_TakeMouse(float* pX, float* pY, int* pLeft, int* pRight, int* pWheel);
void port_MouseEndFrame();
void port_SetGameCursor(); // cursor.cpp
// The left button is held, for dragging.
bool port_MouseLeftDown();
// The position in the game's frame.
void port_MousePos(float* pX, float* pY);
void port_MouseWindowPos(float* pX, float* pY);

// The size of the frame the game draws (video_port.cpp).
void port_FrameSize(int* pW, int* pH);
float port_PixelScale();
// A movie frame (bink.cpp): RGBA rows presented alone, letterboxed; it counts as a test frame.
void port_ShowMovieFrame(const unsigned char* pRgba, int width, int height);

// Movie sound (miles.cpp): 16-bit PCM queued as it is decoded, mixed with the game's at the master volume.
// Open is false without a sound driver.
bool port_MovieSoundOpen(int rate, int channels);
void port_MovieSoundQueue(const void* pPcm, int bytes);
void port_MovieSoundClose();

// Keyboard events for the game (dinput.cpp).
DWORD port_DikFromScancode(SDL_Scancode sc);
void port_PushKey(DWORD dik, bool down);
bool port_DikHeld(DWORD dik);

// Game state the gamepad needs (port/src/game_hooks.cpp).
bool port_GameRunning();
bool port_QuitMessageShown(); // or the pause menu
bool port_MenuCapturing(); // a menu waits for the input to bind to a control
bool port_FrontendActive();
bool port_FrontendTyping(); // a player name or password: the letters type it
bool port_ChatTyping(); // a network game's chat line: every key types, no second key binding acts
// A network game's round keys: 1 Back shows the scoreboard, 2 the results: the d-pad and A are the arrows and Enter too
// (a map); 0 neither
int port_NetRoundPad();
bool port_MenuUsesMouse(); // the frontend or the pause menu
bool port_DebugKeys(); // the game's do_debug_keys debug setting
// TWIN STICK and the local player with the controls on: 1 on foot, 2 in a vehicle, else 0.
int port_TwinStick();
// CONTROLS CLASSIC D-PAD (the console controls).
bool port_DpadControls();
bool port_ControlHeld(int control);
// TWIN STICK aims: on foot, or in a vehicle with a roof gun.
bool port_TwinStickAims();
// The local player with the controls on, in a vehicle or driving one by remote control, in either CONTROLS style.
bool port_Driving();
// The same, in a fire truck, tank or gun jeep.
bool port_DrivingRoofGun();
// Tests (GTA2_TEST_CAR): a car of that model at that offset from the player, in blocks, who then gets in.
void port_TestCar(int model, float dx, float dy);
// Tests (GTA2_TEST_AT): the player, or his vehicle turned to that heading (degrees), moved to that point in blocks.
// Returns what moved.
const char* port_TestTeleport(float x, float y, float degrees);
// Tests (GTA2_TEST_TRAIN): the player sent into that train (0 the first with a passenger carriage) at its next stop;
// call once per step. Returns 0 no such train, 1 waiting for its doors, 2 boarding, 3 riding.
int port_TestTrain(int index);
// Tests (GTA2_TEST_BOOM): cars parked in two rows of that spacing around the player (step 0), set burning one after
// another, each blown up a few seconds later; call once per step from 0 on. Returns the cars still in play.
int port_TestBoom(unsigned step, int count, float spacing);
// Tests (GTA2_TEST_WANTED): the player's wanted level raised to that many stars; call once per step.
void port_TestWanted(int stars);
// The local player in a vehicle or driving one by remote control, in any game (port_Driving: single player only).
bool port_InVehicle();
// The local player on his way into a vehicle (walking to it or getting in).
bool port_EnteringCar();
// The player's vehicle: how far RT, LT and the stick press FORWARD, BACKWARD and the steering, 0 to 1, 1 for
// a key or the d-pad (pad.cpp).
void port_PadVehicleInput(float* pForward, float* pBackward, float* pSteer);

// Every SDL event, as the message loop pumps them.
void port_OnInputEvent(const SDL_Event& e);

// The system takes the game away (HOME Menu, sleep) and gives it back (kernel.cpp): the game's clocks
// leave that time out and the sound pauses, so it goes on where it stopped.
void port_Suspend(bool suspended);
// SDL_GetTicksNS without the time suspended: timeGetTime and the frame loop's clock.
unsigned long long port_GameTicksNs();
void port_SuspendSound(bool suspended); // miles.cpp
// Stops the 2D samples playing from that memory, before the game loads other sounds over it (miles.cpp).
void port_StopSamplesIn(const void* p, size_t len);
// After sounds were loaded there, from AIL_mem_alloc_lock (miles.cpp).
void port_SoundDataLoaded(const void* p, size_t len);

#include "../../renderer/port_exports.hpp"

// Exports of a DLL the game loads by name, linked into the executable instead.
void port_RegisterDll(const char* name, const PortExport* pExports, int count);
