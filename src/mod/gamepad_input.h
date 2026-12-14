#pragma once

// The parts of the controller reader that need no Windows, so they can be tested alone
// (tools/linux/gamepad_test.cpp).

#include <cstddef>
#include <cstdint>

enum Button {
    kCross, kCircle, kSquare, kTriangle, kL1, kR1, kL2, kR2,
    kCreate, kOptions, kL3, kR3, kUp, kDown, kLeft, kRight,
    kSwapUp, kSwapDown, kSwapLeft, kSwapRight,  // the right stick
    kButtonCount
};

constexpr uint32_t kDirections = (1u << kUp) | (1u << kDown) | (1u << kLeft) | (1u << kRight);

inline bool IsDualShock4(uint16_t product) { return product == 0x05C4 || product == 0x09CC; }

// The left stick as a D-pad: one direction at a time, or 0. `before` is the last answer;
// a direction is kept until the stick clearly leaves it, so a shaky thumb sends no extra
// moves. Sticks rest near 128; 0 is left or up.
inline uint32_t StickDirection(int x, int y, uint32_t before) {
    constexpr int kOn = 62, kOff = 45, kTurn = 25;
    const int sideways = x - 128, down = y - 128;
    const int across = sideways < 0 ? -sideways : sideways, along = down < 0 ? -down : down;
    const uint32_t h = 1u << (sideways < 0 ? kLeft : kRight), v = 1u << (down < 0 ? kUp : kDown);
    if (before == h && across > kOff && along < across + kTurn) return h;
    if (before == v && along > kOff && across < along + kTurn) return v;
    if (across <= kOn && along <= kOn) return 0;
    return across > along ? h : v;
}

constexpr uint32_t kSwaps = (1u << kSwapUp) | (1u << kSwapDown) | (1u << kSwapLeft) | (1u << kSwapRight);

// The right stick: one swap for each flick. The answer stays the same until the stick is
// back in the middle, so holding it or rolling it round the edge cannot swap twice.
inline uint32_t FlickDirection(int x, int y, uint32_t before) {
    constexpr int kMiddle = 40;
    const int across = x < 128 ? 128 - x : x - 128, along = y < 128 ? 128 - y : y - 128;
    if (before) return across > kMiddle || along > kMiddle ? before : 0;
    return StickDirection(x, y, 0) << (kSwapUp - kUp);
}

struct Sticks {
    int leftX = 128, leftY = 128, rightX = 128, rightY = 128;
};

// Reads the buttons out of one PlayStation input report. False if it holds none.
// `usb` is whether the pad's reports are 64 bytes long. Layouts as in Linux's
// hid-playstation.c (facts only): the two pads keep their buttons in different places.
inline bool DecodePlayStation(const uint8_t* r, size_t size, uint16_t product, bool usb, uint32_t* held,
                              Sticks* sticks) {
    size_t at, stick = 1;
    if (size < 1) return false;
    if (IsDualShock4(product)) {
        if (r[0] == 0x01) at = 5;       // USB, and the short Bluetooth report
        else if (r[0] == 0x11) at = 7, stick = 3;  // the full Bluetooth report
        else return false;
    } else {
        if (r[0] == 0x31) at = 9, stick = 2;    // the full Bluetooth report
        else if (r[0] == 0x01) at = usb ? 8 : 5;  // USB, or the short Bluetooth report
        else return false;
    }
    if (size < at + 2) return false;
    const int b0 = r[at], b1 = r[at + 1];
    uint32_t now = 0;
    if (b0 & 0x20) now |= 1u << kCross;
    if (b0 & 0x40) now |= 1u << kCircle;
    if (b0 & 0x10) now |= 1u << kSquare;
    if (b0 & 0x80) now |= 1u << kTriangle;
    for (int bit = 0; bit < 8; ++bit)  // L1 R1 L2 R2 Create Options L3 R3, in this order
        if (b1 & (1 << bit)) now |= 1u << (kL1 + bit);
    const int hat = b0 & 0x0F;  // 0 is up, then clockwise; 8 is released
    if (hat == 7 || hat == 0 || hat == 1) now |= 1u << kUp;
    if (hat >= 3 && hat <= 5) now |= 1u << kDown;
    if (hat >= 5 && hat <= 7) now |= 1u << kLeft;
    if (hat >= 1 && hat <= 3) now |= 1u << kRight;
    *held = now;
    *sticks = {r[stick], r[stick + 1], r[stick + 2], r[stick + 3]};
    return true;
}

// Decides which keys to send on each tick.
class PressTracker {
public:
    // `pressed`: buttons that went down since the last tick, even if already up again.
    // `held`: buttons down now. `active`: whether the game is the window in front.
    uint32_t Tick(uint32_t pressed, uint32_t held, bool active, uint32_t now) {
        if (!active) {  // forget what was pressed for another window
            last_ = held;
            repeatAt_ = now + kFirstRepeatMs;
            return 0;
        }
        uint32_t send = pressed;
        if (pressed & kDirections) {
            repeatAt_ = now + kFirstRepeatMs;
        } else if ((held & kDirections) && (held & kDirections) == (last_ & kDirections) &&
                   static_cast<int32_t>(now - repeatAt_) >= 0) {
            // Holding a direction repeats it, like a held arrow key.
            send |= held & kDirections;
            repeatAt_ = now + kNextRepeatMs;
        }
        last_ = held;
        return send;
    }

private:
    static constexpr uint32_t kFirstRepeatMs = 400, kNextRepeatMs = 150;
    uint32_t last_ = 0, repeatAt_ = 0;
};
