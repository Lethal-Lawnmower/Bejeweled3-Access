"""Checks the C++ effects against Haptic Vision's Python ones, message by message.

Usage, with Haptic Vision's Python: python compare_effects.py HAPTIC_VISION_FOLDER RENDERER [...]
where RENDERER is the built render_effect (several words if it needs wine).
Effects without chance must match almost exactly; those with it are compared by strength over time.
"""

import subprocess
import sys

sys.path.insert(0, sys.argv[1])
import numpy
from haptic_vision import bejeweled, settings

columns = (0, 1, 3, 3.5, 5, 7)
exact = [f"cursor {c} 3 {colour} {flags}" for c in (0, 3, 7) for colour in range(-1, 7) for flags in (0, 1, 2, 4, 5)]
exact += [f"land {c} {row} {speed}" for c in (0, 4, 7) for row in range(8) for speed in (3.2, 8.4, 24.0)]
exact += [f"boom {c} 2 {flags}" for c in (0, 3, 7) for flags in (1, 4, 5)]
exact += [f"select {c} {on}" for c in (0, 3, 7) for on in (0, 1)] + ["special 4 4 1", "badswap 3", "board 1", "nothing 1"]
chance = [f"clear {n} {c} {chain}" for n in (1, 3, 5, 12) for c in columns for chain in (1, 3, 20)] + ["boom 2 2 2"]
REPEATS = 60

translator = bejeweled.Translator(settings.load()["bejeweled"], numpy.random.default_rng(3))


def rendered(messages):
    data = subprocess.run(sys.argv[2:], input="".join(m + "\n" for m in messages).encode(), capture_output=True, check=True).stdout
    for _ in messages:
        head, _, data = data.partition(b"\n")
        size = int(head) * 16
        yield numpy.frombuffer(data[:size]).reshape(-1, 2)
        data = data[size:]


def outline(effects):
    """Average strength of each hand in 10 ms steps, over many goes."""
    return numpy.sqrt(numpy.mean([(e[: len(e) // 480 * 480].reshape(-1, 480, 2) ** 2).mean(axis=1) for e in effects], axis=0))


worst = 0.0
for message, ours in zip(exact, rendered(exact)):
    reference = translator.effect(message)
    reference = numpy.zeros((0, 2)) if reference is None else reference
    assert ours.shape == reference.shape, (message, ours.shape, reference.shape)
    worst = max(worst, numpy.abs(ours - reference).max(initial=0))
print(f"{len(exact)} exact effects, largest difference {worst:.1e}")
assert worst < 1e-6

worst = 0.0
for message in chance:
    ours = list(rendered([message] * REPEATS))
    reference = [translator.effect(message) for _ in range(REPEATS)]
    assert ours[0].shape == reference[0].shape, message
    a, b = outline(ours), outline(reference)
    worst = max(worst, numpy.abs(a - b).max() / b.max())
print(f"{len(chance)} effects with chance, {REPEATS} of each: largest difference in strength {worst:.0%} of the peak")
assert worst < 0.2
