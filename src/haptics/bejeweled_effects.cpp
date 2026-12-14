#include "bejeweled_effects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace haptics {

namespace {

constexpr int kColumns = 8, kRows = 8;
constexpr int kFlame = 0x1, kHypercube = 0x2, kStar = 0x4;

double Side(double column) { return std::min(1.0, std::max(0.0, column / (kColumns - 1))); }

Effect Squeezed(Effect effect, double drive, double strength) {
    for (Mono* hand : {&effect.left, &effect.right})
        for (double& value : *hand) value = strength * std::tanh(drive * value);
    return effect;
}

// How each gem feels under the cursor: they differ in pitch, length and number of taps.
Effect GemTouch(int colour, double side) {
    switch (colour) {
        case -1: {  // hypercube: a quick run up
            std::vector<Effect> run;
            for (double hz : {150, 200, 250, 300}) run.push_back(Cut(Tap(hz, 0.006, 0.8, side), 1400));
            return Joined(run);
        }
        case 0: return Tap(72, 0.05, 1.0, side);                                                   // one deep thud
        case 1: return Joined({Tap(130, 0.012, 0.9, side), Tap(130, 0.012, 0.9, side)});           // two middle knocks
        case 2: return Tap(190, 0.10, 0.8, side);                                                  // one long ring
        case 3: {                                                                                  // three ticks
            const Effect tick = Cut(Tap(310, 0.004, 0.8, side), 1500), quick = Rest(0.045);
            return Joined({tick, quick, tick, quick, tick, quick});
        }
        case 4: return Tap(330, 0.005, 0.9, side);                                                 // one sharp tick
        case 5: return Joined({Tap(90, 0.02, 0.8, side), Tap(250, 0.02, 0.8, side)});              // low then high
        case 6: return Joined({Tap(250, 0.02, 0.8, side), Tap(90, 0.02, 0.8, side)});              // high then low
        default: return {};
    }
}

Effect Cursor(double column, int colour, int flags, const Strengths& strengths) {
    const double side = Side(column);
    Effect out = GemTouch(colour, side);
    if (out.size() && (flags & (kFlame | kStar))) {  // a special gem has a shimmer after it
        out = Joined({out, Cut(Tap(330, 0.004, 0.6, side), 1300), Cut(Tap(330, 0.004, 0.45, side), 1300),
                      Cut(Tap(330, 0.004, 0.3, side), 1300)});
    }
    Scale(&out, strengths.cursor);
    return out;
}

Effect Select(double column, bool on, const Strengths& strengths) {
    const double level = 0.8;
    const Effect both = on ? Layered({Tap(330, 0.004, 0.9 * level), Joined({Rest(0.012), Tap(110, 0.022, level)})})
                           : Joined({Tap(110, 0.012, 0.45 * level), Tap(300, 0.004, 0.35 * level)});
    Effect out = Place(both.left, Side(column), on ? 0.8 : 0.4);
    Scale(&out, strengths.cursor);
    return out;
}

// A blast where the gems were, then shards flying out to both sides. Chains climb in pitch.
Effect Clear(double count, double column, int chain, const Strengths& strengths, Random* random) {
    const double side = Side(column);
    const double size = std::min(1.0, 0.55 + 0.09 * std::min(10, std::max(1, static_cast<int>(count))));
    const double climb = std::pow(2.0, std::min(std::max(chain - 1, 0), 8) * 2 / 12.0);
    Mono density(static_cast<size_t>(0.42 * kSampleRate));
    for (size_t i = 0; i < density.size(); ++i) {
        const double time = static_cast<double>(i) / kSampleRate;
        density[i] = 420 * size * std::exp(-time / 0.10) * std::min(1.0, time / 0.01);
    }
    std::vector<Effect> parts = {Cut(Place(Tap(88 * climb, 0.06, 1.0).left, side, 1.0), density.size())};
    for (double hand : {kLeftHand, kRightHand}) {
        Effect shards = Place(Grains(density, 150, 420, 0.003, 0.012, random), hand, 1.0);
        Scale(&shards, 0.35 * (1 - 0.6 * std::fabs(side - hand)));
        parts.push_back(std::move(shards));
    }
    return Squeezed(Layered(parts), 1.3, size * strengths.explosion);
}

// A special gem going off: deeper and longer than a plain match.
Effect Boom(double column, int flags, const Strengths& strengths, Random* random) {
    const double side = Side(column);
    std::vector<Effect> parts = {Tap(58, 0.16, 1.0), Tap(95, 0.09, 0.8, side)};
    std::vector<Effect> run;
    if (flags & kHypercube) {
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        for (int zap = 0; zap < 12; ++zap) {
            const double hz = 200 + 130 * unit(*random);
            run.push_back(Cut(Tap(hz, 0.005, 0.8, unit(*random)), 1900));
        }
    } else if (flags & kStar) {  // lightning running out to both sides
        for (int step = 0; step < 6; ++step)
            run.push_back(Cut(Layered({Tap(280, 0.005, 0.8, std::max(0.0, side - step / 6.0)),
                                       Tap(280, 0.005, 0.8, std::min(1.0, side + step / 6.0))}), 2000));
    }
    if (!run.empty()) parts.push_back(Joined(run));
    return Squeezed(Layered(parts), 1.2, strengths.explosion);
}

Effect Special(double column, const Strengths& strengths) {
    std::vector<Effect> rise;
    for (double hz : {150, 200, 270}) rise.push_back(Cut(Tap(hz, 0.02, 0.8, Side(column)), 3000));
    Effect out = Joined(rise);
    Scale(&out, strengths.explosion);
    return out;
}

// Higher in the stack is a higher note; a longer fall lands harder.
Effect Land(double column, double row, double speed, const Strengths& strengths) {
    const double height = (kRows - 1 - row) / (kRows - 1);
    Effect out = Tap(80 + 190 * height, 0.014, std::min(1.0, 0.4 + speed / 30), Side(column));
    Scale(&out, strengths.stacking);
    return out;
}

Effect BadSwap(const Strengths& strengths) {
    Effect out = Joined({Tap(130, 0.05, 0.6), Tap(85, 0.08, 0.6)});
    Scale(&out, strengths.cursor);
    return out;
}

}  // namespace

Effect EffectFor(const char* message, const Strengths& strengths, Random* random) {
    char name[16] = {};
    double v[4] = {};
    const int values = std::sscanf(message, "%15s %lf %lf %lf %lf", name, &v[0], &v[1], &v[2], &v[3]) - 1;
    const auto is = [&](const char* wanted, int needed) { return values == needed && !std::strcmp(name, wanted); };
    if (is("cursor", 4)) return Cursor(v[0], static_cast<int>(v[2]), static_cast<int>(v[3]), strengths);
    if (is("select", 2)) return Select(v[0], v[1] != 0, strengths);
    if (is("clear", 3)) return Clear(v[0], v[1], static_cast<int>(v[2]), strengths, random);
    if (is("boom", 3)) return Boom(v[0], static_cast<int>(v[2]), strengths, random);
    if (is("special", 3)) return Special(v[0], strengths);
    if (is("land", 3)) return Land(v[0], v[1], v[2], strengths);
    if (is("badswap", 1)) return BadSwap(strengths);
    return {};
}

}  // namespace haptics
