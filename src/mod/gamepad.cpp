// Controller support: buttons become the keys the mod and the game already understand.
//
// PlayStation names (Xbox in brackets):
//   D-pad or left stick  arrows (menus: move; board: move the cursor; after Cross: swap)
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

#include <cstdint>
#include <cstring>

#include "log.h"
#include "speech.h"

namespace {

enum Button {
    kCross, kCircle, kSquare, kTriangle, kL1, kR1, kL2, kR2,
    kCreate, kOptions, kL3, kR3, kUp, kDown, kLeft, kRight, kButtonCount
};

const WORD kKeys[kButtonCount] = {
    VK_SPACE, VK_ESCAPE, 'Q', 'E', 'X', 'H', 'N', 'T',
    VK_F1, VK_F6, VK_F5, 'M', VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
};

volatile LONG g_hidHeld = 0;     // PlayStation pad, bit per Button
volatile LONG g_hidPresent = 0;
LONG g_lastHeld = 0;
DWORD g_repeatAt = 0;
bool g_xboxNames = false;

// ---- XInput (loaded on first use; Xbox pads, and any pad Steam Input shows as one)
struct XState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
using XGetState = DWORD(WINAPI*)(DWORD, XState*);
XGetState g_xget = nullptr;
bool g_xSeen[4] = {};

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
    };
    LONG held = 0;
    for (DWORD pad = 0; pad < 4; ++pad) {
        XState s = {};
        bool on = g_xget(pad, &s) == 0;
        if (on != g_xSeen[pad]) {
            g_xSeen[pad] = on;
            Log("gamepad: XInput pad %lu %s", pad, on ? "connected" : "gone");
        }
        if (!on) continue;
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
        Log("gamepad: PlayStation controller %04x opened (%s)", product, reportLen == 64 ? "USB" : "Bluetooth");
        InterlockedExchange(&g_hidPresent, 1);
        uint8_t r[128];
        DWORD got = 0;
        while (ReadFile(dev, r, sizeof r, &got, nullptr)) {
            int b0, b1;
            if (r[0] == 0x31 && got >= 12) { b0 = r[9]; b1 = r[10]; }
            else if (r[0] == 0x01 && reportLen == 64 && got >= 11) { b0 = r[8]; b1 = r[9]; }
            else if (r[0] == 0x01 && got >= 8) { b0 = r[5]; b1 = r[6]; }
            else continue;
            LONG now = 0;
            if (b0 & 0x20) now |= 1 << kCross;
            if (b0 & 0x40) now |= 1 << kCircle;
            if (b0 & 0x10) now |= 1 << kSquare;
            if (b0 & 0x80) now |= 1 << kTriangle;
            if (b1 & 0x01) now |= 1 << kL1;
            if (b1 & 0x02) now |= 1 << kR1;
            if (b1 & 0x04) now |= 1 << kL2;
            if (b1 & 0x08) now |= 1 << kR2;
            if (b1 & 0x10) now |= 1 << kCreate;
            if (b1 & 0x20) now |= 1 << kOptions;
            if (b1 & 0x40) now |= 1 << kL3;
            if (b1 & 0x80) now |= 1 << kR3;
            int hat = b0 & 0x0F;
            if (hat == 7 || hat == 0 || hat == 1) now |= 1 << kUp;
            if (hat >= 3 && hat <= 5) now |= 1 << kDown;
            if (hat >= 5 && hat <= 7) now |= 1 << kLeft;
            if (hat >= 1 && hat <= 3) now |= 1 << kRight;
            InterlockedExchange(&g_hidHeld, now);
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
    if (!xinput) held = g_hidHeld;
    bool wasXbox = g_xboxNames;
    g_xboxNames = xinput && !g_hidPresent;
    static bool announced = false;
    if (!announced && (xinput || g_hidPresent)) {
        announced = true;
        Speak(L"Controller found. Create for help.", false);
    }
    if (wasXbox != g_xboxNames) Log("gamepad: %s button names", g_xboxNames ? "Xbox" : "PlayStation");

    LONG pressed = held & ~g_lastHeld;
    DWORD now = GetTickCount();
    const LONG dirs = (1 << kUp) | (1 << kDown) | (1 << kLeft) | (1 << kRight);
    if (pressed & dirs) g_repeatAt = now + 400;
    // Holding a direction repeats it, like a held arrow key.
    if (!(pressed & dirs) && (held & dirs) && (held & dirs) == (g_lastHeld & dirs) &&
        static_cast<LONG>(now - g_repeatAt) >= 0) {
        pressed |= held & dirs;
        g_repeatAt = now + 150;
    }
    g_lastHeld = held;
    for (int b = 0; b < kButtonCount; ++b)
        if (pressed & (1 << b)) PostKey(hwnd, kKeys[b]);
}

const wchar_t* GamepadHelp(bool onBoard) {
    if (g_xboxNames)
        return onBoard
            ? L"Controller: D-pad or left stick moves the cursor. A selects a gem, then a direction swaps it. "
              L"Y where am I. X the four gems around. RB hint. LB next special gem. LT moves made. "
              L"RT time left. Menu score and progress. Right stick click mode details. "
              L"Left stick click repeat. B game menu. View this help."
            : L"Controller: D-pad moves. A presses. Left and right change a slider. B goes back. "
              L"Menu game status. Left stick click repeat. View this help.";
    return onBoard
        ? L"Controller: D-pad or left stick moves the cursor. Cross selects a gem, then a direction swaps it. "
          L"Triangle where am I. Square the four gems around. R1 hint. L1 next special gem. L2 moves made. "
          L"R2 time left. Options score and progress. R3 mode details. L3 repeat. "
          L"Circle game menu. Create this help."
        : L"Controller: D-pad moves. Cross presses. Left and right change a slider. Circle goes back. "
          L"Options game status. L3 repeat. Create this help.";
}
