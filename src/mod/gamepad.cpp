// Controller support: buttons become the keys the mod and the game already understand.
//
// PlayStation names (Xbox in brackets):
//   D-pad or left stick  arrows (menus: move; board: move the cursor; after Cross: swap)
//   Right stick          W, A, S, D: swap the gem under the cursor (only on a board)
//   Cross (A)            Space: press a button, select a gem
//   Circle (B)           Escape: back, or the game menu during play
//   Triangle (Y)         E: where am I        Square (X)   Q: the four gems around
//   L1 (LB)              X: next special gem  R1 (RB)      H: hint
//   L2 (LT)              N: moves made        R2 (RT)      T: time left
//   Create (View)        F1: help             Options (Menu) F6: score and progress
//   L3                   F5: repeat           R3           M: mode details
//
// Keys are posted to the game window, so they pass through the mod's window procedure
// exactly like real key presses. The mod only listens to the controller; it never
// writes to it.

#include "gamepad.h"

extern "C" {
#include <hidsdi.h>
}
#include <setupapi.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "gamepad_input.h"
#include "log.h"
#include "navigator.h"
#include "speech.h"

namespace {

const WORD kKeys[kButtonCount] = {
    VK_SPACE, VK_ESCAPE, 'Q', 'E', 'X', 'H', 'N', 'T',
    VK_F1, VK_F6, VK_F5, 'M', VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
    'W', 'S', 'A', 'D',
};

volatile LONG g_hidHeld = 0;     // PlayStation pad, bit per Button
volatile LONG g_hidPressed = 0;  // went down since the last tick
volatile LONG g_hidPresent = 0;
LONG g_xLastHeld = 0;
PressTracker g_tracker;
bool g_xboxNames = false;

// ---- XInput (loaded on first use; Xbox pads, and any pad Steam Input shows as one)
struct XState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
using XGetState = DWORD(WINAPI*)(DWORD, XState*);
XGetState g_xget = nullptr;
bool g_xSeen[4] = {};
uint32_t g_xFlick[4] = {};
DWORD g_xLastLook[4] = {};  // asking for a pad that is not there is slow, so ask rarely
constexpr DWORD kMissingPadMs = 1000;

LONG ReadXInput(bool* any) {
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE x = LoadLibraryW(L"xinput1_4.dll");
        if (!x) x = LoadLibraryW(L"xinput9_1_0.dll");
        if (x) g_xget = reinterpret_cast<XGetState>(GetProcAddress(x, "XInputGetState"));
        Log("gamepad: XInput %s", g_xget ? "loaded" : "not found");
    }
    *any = false;
    if (!g_xget) return 0;
    static const WORD bits[kButtonCount] = {
        0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200, 0, 0,
        0x0020, 0x0010, 0x0040, 0x0080, 0x0001, 0x0002, 0x0004, 0x0008,
        0, 0, 0, 0,
    };
    LONG held = 0;
    for (DWORD pad = 0; pad < 4; ++pad) {
        const DWORD now = GetTickCount();
        if (!g_xSeen[pad] && now - g_xLastLook[pad] < kMissingPadMs) continue;
        XState s = {};
        bool on = g_xget(pad, &s) == 0;
        g_xLastLook[pad] = now;
        if (on != g_xSeen[pad]) {
            g_xSeen[pad] = on;
            Log("gamepad: XInput pad %lu %s", pad, on ? "connected" : "gone");
        }
        if (!on) {
            g_xFlick[pad] = 0;
            continue;
        }
        *any = true;
        for (int b = 0; b < kButtonCount; ++b)
            if (bits[b] && (s.buttons & bits[b])) held |= 1 << b;
        if (s.lt > 100) held |= 1 << kL2;
        if (s.rt > 100) held |= 1 << kR2;
        // The left stick works as the D-pad.
        if (s.ly > 16000) held |= 1 << kUp;
        if (s.ly < -16000) held |= 1 << kDown;
        if (s.lx < -16000) held |= 1 << kLeft;
        if (s.lx > 16000) held |= 1 << kRight;
        // XInput counts up as positive; FlickDirection wants 0 to 255 with 0 at the top.
        g_xFlick[pad] = FlickDirection(128 + s.rx / 258, 128 - s.ry / 258, g_xFlick[pad]);
        held |= static_cast<LONG>(g_xFlick[pad]);
    }
    return held;
}

// ---- PlayStation controllers (DualSense, DualSense Edge, DualShock 4), read as HID
// The same reader as Dudes NoSight: USB report 01, Bluetooth report 31, and the short
// Bluetooth report 01 a pad sends before anything switches it to the full one.
DWORD WINAPI HidThread(void*) {
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);
    for (;;) {
        HANDLE dev = INVALID_HANDLE_VALUE;
        USHORT reportLen = 0, product = 0;
        HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        SP_DEVICE_INTERFACE_DATA ifd = {};
        ifd.cbSize = sizeof ifd;
        for (DWORD i = 0; set != INVALID_HANDLE_VALUE && dev == INVALID_HANDLE_VALUE &&
                          SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, &ifd);
             ++i) {
            DWORD need = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &need, nullptr);
            if (!need) continue;
            BYTE* buf = new BYTE[need];
            auto* det = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf);
            det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            HANDLE h = INVALID_HANDLE_VALUE;
            if (SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, need, nullptr, nullptr))
                h = CreateFileW(det->DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, 0, nullptr);
            delete[] buf;
            if (h == INVALID_HANDLE_VALUE) continue;
            HIDD_ATTRIBUTES at = {};
            at.Size = sizeof at;
            bool sony = HidD_GetAttributes(h, &at) && at.VendorID == 0x054C &&
                        (at.ProductID == 0x0CE6 || at.ProductID == 0x0DF2 || at.ProductID == 0x05C4 ||
                         at.ProductID == 0x09CC);
            PHIDP_PREPARSED_DATA pp = nullptr;
            HIDP_CAPS caps = {};
            if (sony && HidD_GetPreparsedData(h, &pp)) {
                HidP_GetCaps(pp, &caps);
                HidD_FreePreparsedData(pp);
            }
            if (sony && caps.UsagePage == 1 && (caps.Usage == 4 || caps.Usage == 5)) {
                dev = h;
                reportLen = caps.InputReportByteLength;
                product = at.ProductID;
            } else {
                CloseHandle(h);
            }
        }
        if (set != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set);
        if (dev == INVALID_HANDLE_VALUE) {
            Sleep(3000);
            continue;
        }
        const bool usb = reportLen == 64;
        Log("gamepad: PlayStation controller %04x opened (%s)", product, usb ? "USB" : "Bluetooth");
        InterlockedExchange(&g_hidPresent, 1);
        // Windows refuses a buffer shorter than the longest report (547 bytes for a
        // DualShock 4 over Bluetooth).
        std::vector<uint8_t> r(std::max<size_t>(reportLen, 128));
        uint32_t before = 0, stick = 0, flick = 0;
        DWORD got = 0;
        while (ReadFile(dev, r.data(), static_cast<DWORD>(r.size()), &got, nullptr)) {
            uint32_t now = 0;
            Sticks sticks;
            if (!DecodePlayStation(r.data(), got, product, usb, &now, &sticks)) continue;
            stick = StickDirection(sticks.leftX, sticks.leftY, stick);
            flick = FlickDirection(sticks.rightX, sticks.rightY, flick);
            now |= stick | flick;
            // Note the press itself, so a tap shorter than one tick still counts. The
            // press goes first: the tick must never see a button held but not pressed.
            InterlockedOr(&g_hidPressed, static_cast<LONG>(now & ~before));
            before = now;
            InterlockedExchange(&g_hidHeld, static_cast<LONG>(now));
        }
        CloseHandle(dev);
        InterlockedExchange(&g_hidHeld, 0);
        InterlockedExchange(&g_hidPresent, 0);
        Log("gamepad: PlayStation controller closed (error %lu)", GetLastError());
        Sleep(1000);
    }
}

void PostKey(HWND hwnd, WORD vk) {
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LPARAM down = 1 | (static_cast<LPARAM>(scan) << 16);
    if (vk >= VK_LEFT && vk <= VK_DOWN) down |= 1 << 24;  // extended key, like the real arrows
    PostMessageW(hwnd, WM_KEYDOWN, vk, down);
    PostMessageW(hwnd, WM_KEYUP, vk, down | (1u << 30) | (1u << 31));
}

// The controller is read whichever window is in front, so check before acting on it.
bool GameIsInFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    static bool was = true;
    const bool is = process == GetCurrentProcessId();
    if (is != was) Log("gamepad: %s", is ? "game in front, listening" : "another window in front, ignoring the controller");
    was = is;
    return is;
}

}  // namespace

void GamepadStart() {
    HANDLE t = CreateThread(nullptr, 0, HidThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

void GamepadTick(HWND hwnd) {
    // An Xbox pad, or a PlayStation pad that Steam Input shows as one, comes through
    // XInput. Then the raw PlayStation reading is ignored, so no press counts twice.
    bool xinput = false;
    LONG held = ReadXInput(&xinput);
    LONG pressed = held & ~g_xLastHeld;
    g_xLastHeld = held;
    const LONG hidPressed = InterlockedExchange(&g_hidPressed, 0);
    if (!xinput) {
        held = g_hidHeld;
        pressed = hidPressed;
    }
    bool wasXbox = g_xboxNames;
    g_xboxNames = xinput && !g_hidPresent;
    static bool announced = false;
    if (!announced && (xinput || g_hidPresent)) {
        announced = true;
        Speak(L"Controller found. Create for help.", false);
    }
    if (wasXbox != g_xboxNames) Log("gamepad: %s button names", g_xboxNames ? "Xbox" : "PlayStation");

    uint32_t keys = g_tracker.Tick(static_cast<uint32_t>(pressed), static_cast<uint32_t>(held),
                                   GameIsInFront(), GetTickCount());
    if (!NavigatorOnBoard()) keys &= ~kSwaps;  // elsewhere W, A, S and D would be typed letters
    for (int b = 0; b < kButtonCount; ++b)
        if (keys & (1u << b)) PostKey(hwnd, kKeys[b]);
}

const wchar_t* GamepadHelp(bool onBoard) {
    if (g_xboxNames)
        return onBoard
            ? L"Controller: D-pad or left stick moves the cursor. A selects a gem, then a direction swaps it. "
              L"Or flick the right stick to swap at once. "
              L"Y where am I. X the four gems around. RB hint. LB next special gem. LT moves made. "
              L"RT time left. Menu score and progress. Right stick click mode details. "
              L"Left stick click repeat. B game menu. View this help."
            : L"Controller: D-pad moves. A presses. Left and right change a slider. B goes back. "
              L"Menu game status. Left stick click repeat. View this help.";
    return onBoard
        ? L"Controller: D-pad or left stick moves the cursor. Cross selects a gem, then a direction swaps it. "
          L"Or flick the right stick to swap at once. "
          L"Triangle where am I. Square the four gems around. R1 hint. L1 next special gem. L2 moves made. "
          L"R2 time left. Options score and progress. R3 mode details. L3 repeat. "
          L"Circle game menu. Create this help."
        : L"Controller: D-pad moves. Cross presses. Left and right change a slider. Circle goes back. "
          L"Options game status. L3 repeat. Create this help.";
}
