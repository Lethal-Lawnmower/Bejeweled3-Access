// Writes effects as raw doubles (left, right) for compare_effects.py; plays nothing.
// Input: one message a line. Output for each: the number of samples as a line, then the samples.
// With --time it prints how long each took instead.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "bejeweled_effects.h"

int main(int count, char** words) {
    const bool timing = count > 1 && !std::strcmp(words[1], "--time");
#ifdef _WIN32
    if (!timing) _setmode(_fileno(stdout), _O_BINARY);
#endif
    haptics::Random random(7);
    char line[100];
    while (std::fgets(line, sizeof line, stdin)) {
        const auto began = std::chrono::steady_clock::now();
        const haptics::Effect effect = haptics::EffectFor(line, {}, &random);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        if (timing) {
            std::printf("%.2f ms  %s", ms, line);
            continue;
        }
        std::printf("%u\n", static_cast<unsigned>(effect.size()));
        for (size_t i = 0; i < effect.size(); ++i) {
            const double pair[2] = {effect.left[i], effect.right[i]};
            std::fwrite(pair, sizeof(double), 2, stdout);
        }
    }
}
