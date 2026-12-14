#pragma once

// Plays effects on the motors of a DualSense connected by USB (Windows; also under Wine).
// The pad is a four-channel sound device; channels 3 and 4 are the left and right motors.
// Facts and sources: docs/haptics.md. No other sound device is ever used, the controller is
// never written to, and nothing here needs a game.

#include <functional>
#include <string>

#include "effects.h"

namespace haptics {

class PadOutput {
public:
    // `render` turns a message into an effect; it runs on a thread of its own.
    // `log` takes one line and must be safe to call from any thread.
    using Render = std::function<Effect(const std::string&)>;
    using LogLine = void (*)(const char* format, ...);
    PadOutput(Render render, LogLine log);

    // Opens the pad if needed and keeps looking for it until Stop. Returns at once.
    void Start();
    // Lets the pad go and puts its volume back. Also returns at once.
    void Stop();
    // Plays the message's effect now, on top of what is playing. `small` ones are dropped
    // when a lot is already waiting. Returns at once.
    void Play(const std::string& message, bool small);

private:
    struct State;
    State* state_;  // lives until the program ends, as its threads do
};

}  // namespace haptics
