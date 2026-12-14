#pragma once

#include <windows.h>

// Controller support (0.2.2, added by TheBlindOni with Lethal Lawnmower's permission).
// Reads a PlayStation controller straight from the device (HID) and Xbox controllers
// (or any pad Steam Input presents as one) through XInput, and turns each button into
// the keyboard key the mod and the game already use, so every feature works the same.
void GamepadStart();
// Called from the window's 15 ms controller timer, on the game's own thread.
void GamepadTick(HWND hwnd);
// One sentence listing the controller buttons, for F1.
const wchar_t* GamepadHelp(bool onBoard);
