// Offline checks for src/mod/gamepad_input.h. Build and run from the project folder:
//   g++ -std=c++17 -Wall -Wextra -Isrc/mod tools/linux/gamepad_test.cpp -o build-linux/gamepad_test && build-linux/gamepad_test
#include <cstdio>
#include <vector>

#include "gamepad_input.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("failed, line %d: %s\n", __LINE__, #x); } } while (0)

static void Layout(uint16_t product, bool usb, uint8_t id, size_t size, size_t at, size_t stick) {
    std::vector<uint8_t> r(size, 0x80);
    r[0] = id;
    uint32_t held = 99;
    Sticks s;
    r[stick] = 11, r[stick + 1] = 222, r[stick + 2] = 33, r[stick + 3] = 244;
    r[at] = 0x08, r[at + 1] = 0;
    CHECK(DecodePlayStation(r.data(), size, product, usb, &held, &s) && held == 0);  // nothing pressed
    CHECK(s.leftX == 11 && s.leftY == 222 && s.rightX == 33 && s.rightY == 244);
    r[at] = 0x28;
    CHECK(DecodePlayStation(r.data(), size, product, usb, &held, &s) && held == 1u << kCross);
    r[at] = 0x05, r[at + 1] = 0x82;  // down and left, R1, R3
    CHECK(DecodePlayStation(r.data(), size, product, usb, &held, &s) &&
          held == ((1u << kDown) | (1u << kLeft) | (1u << kR1) | (1u << kR3)));
    CHECK(!DecodePlayStation(r.data(), at + 1, product, usb, &held, &s));  // cut short
}

int main() {
    Layout(0x0CE6, true, 0x01, 64, 8, 1);     // DualSense: USB, Bluetooth full and short
    Layout(0x0CE6, false, 0x31, 78, 9, 2);
    Layout(0x0CE6, false, 0x01, 10, 5, 1);
    Layout(0x09CC, true, 0x01, 64, 5, 1);     // DualShock 4: the same three
    Layout(0x09CC, false, 0x11, 547, 7, 3);
    Layout(0x05C4, false, 0x01, 10, 5, 1);

    const uint32_t L = 1u << kLeft, R = 1u << kRight, U = 1u << kUp, D = 1u << kDown;
    CHECK(StickDirection(128, 128, 0) == 0 && StickDirection(150, 100, 0) == 0);
    CHECK(StickDirection(0, 128, 0) == L && StickDirection(255, 128, 0) == R);
    CHECK(StickDirection(128, 0, 0) == U && StickDirection(128, 255, 0) == D);
    CHECK(StickDirection(180, 128, 0) == 0 && StickDirection(180, 128, R) == R);  // no flutter at the edge
    CHECK(StickDirection(215, 220, R) == R && StickDirection(200, 250, R) == D);  // nor on a diagonal
    CHECK(StickDirection(10, 128, R) == L && StickDirection(128, 128, R) == 0);

    const uint32_t swapLeft = 1u << kSwapLeft;
    CHECK(FlickDirection(128, 128, 0) == 0 && FlickDirection(160, 110, 0) == 0);
    CHECK(FlickDirection(0, 128, 0) == swapLeft && FlickDirection(255, 128, 0) == 1u << kSwapRight);
    CHECK(FlickDirection(128, 0, 0) == 1u << kSwapUp && FlickDirection(128, 255, 0) == 1u << kSwapDown);
    CHECK(FlickDirection(128, 0, swapLeft) == swapLeft);  // rolled round the edge: still the same flick
    CHECK(FlickDirection(120, 140, swapLeft) == 0);       // back in the middle: ready for the next
    PressTracker f;
    int swaps = f.Tick(swapLeft, swapLeft, true, 1000) == swapLeft;
    for (uint32_t now = 1015; now <= 4000; now += 15) swaps += f.Tick(0, swapLeft, true, now) != 0;
    CHECK(swaps == 1);                                    // holding the stick does not repeat

    const uint32_t cross = 1u << kCross, up = 1u << kUp;
    PressTracker t;
    CHECK(t.Tick(cross, 0, true, 1000) == cross);       // a tap already over still counts
    CHECK(t.Tick(0, 0, true, 1015) == 0);               // and counts once
    CHECK(t.Tick(cross, cross, false, 1030) == 0);      // pressed for another window
    CHECK(t.Tick(0, cross, true, 1045) == 0);           // still held on coming back
    CHECK(t.Tick(up, up, true, 2000) == up);
    int repeats = 0;
    for (uint32_t now = 2015; now <= 3000; now += 15) repeats += t.Tick(0, up, true, now) == up;
    CHECK(repeats == 4);                                // after 0.4 s, then about every 0.15 s
    CHECK(t.Tick(0, 0, true, 3015) == 0);
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
