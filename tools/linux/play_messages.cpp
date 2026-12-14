// Plays board messages on a real DualSense, without the game. Input lines: a message (see
// src/mod/haptics.cpp) or "wait MILLISECONDS". Runs on Windows and under Wine.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "bejeweled_effects.h"
#include "pad_output.h"

static void Log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::puts("");
    std::fflush(stdout);
}

int main() {
    haptics::Random random(GetTickCount());
    haptics::PadOutput pad(Log);
    pad.Start();
    Sleep(1000);
    char line[100];
    while (std::fgets(line, sizeof line, stdin)) {
        int ms = 0;
        if (std::sscanf(line, "wait %d", &ms) == 1) Sleep(ms);
        else pad.Play([&random, text = std::string(line)] { return haptics::EffectFor(text.c_str(), {}, &random); },
                      std::strncmp(line, "clear", 5) && std::strncmp(line, "boom", 4));
    }
    Sleep(700);
    pad.Stop();
    Sleep(500);
}
