# Haptics (from version 0.3)

Matches, special gems, falling gems and the cursor can be felt on a PS5 DualSense connected by
USB cable. The mod plays them itself, so players need no second program. On by default (user, 2026-12-13); without such a controller nothing happens.

| Setting in `settings.ini` | Meaning |
|---|---|
| `haptics=on` | the mod plays on the controller (default) |
| `haptics=off` | nothing |
| `haptics=program` | the mod sends the events to a program on this computer instead, such as Haptic Vision (`./haptic-vision bejeweled`), as UDP text to 127.0.0.1 port 47803 |
| `hapticcursor`, `hapticexplosion`, `hapticlanding` | strengths, 0 to 100 |

## Parts

- `src/mod/haptics.cpp`: compares two readings of the board every 15 ms and names the events. It only
  reads the game, and only queues events; effects are made on another thread. The message list is at its top.
- `src/haptics/effects.*`: building blocks (taps, grains, limiting). No Windows, no game.
- `src/haptics/bejeweled_effects.*`: what each event feels like.
- `src/haptics/pad_output.*`: finds the controller and plays to its motors. No game, so other mods can use it.

The effects are a port of the Python in Haptic Vision, which stays the reference. After changing either, build
`tools/linux/render_effect.cpp` and run `tools/linux/compare_effects.py` (commands below).

## The controller on Windows

Connected by USB, the DualSense is also a four-channel, 48 kHz sound device. Channels 3 and 4 are the left and
right motors. The mod opens that device in shared mode and never uses another, so nothing of ours can reach the
speakers or headphones. It never writes to the controller. If Windows uses the pad as its normal sound output, the
mod leaves the volume alone and says so in `mod.log`; otherwise it raises the pad's volume while a board is open.

Learned from other projects' source and test notes (facts only, no code copied; read 2026-12-13):
- PhantomGTX/PhantomPulse (MIT): mix format 48 kHz, 4 channels, float, mask 0x33; left and right motor
  confirmed by feel; matching the pad by container id; Windows can make the pad the default output.
- MaximumFreak/dsz (MIT): a pad set to stereo must be set to Quadraphonic in Windows; reports that use rumble
  silence the sound-driven motors, even at zero strength.
- libsdl-org/SDL (zlib), `SDL_hidapi_ps5.c`: the same rumble flags.

## Evidence (2026-12-13)

- Effects: 211 without chance equal the Python ones within 2e-13; 73 with chance agree within 5% in strength.
- Output: run as a Windows program under Wine on a real DualSense and recorded: only channels 3 and 4 carried
  anything, on the right sides, at the designed strengths.
- The earlier route through Haptic Vision was played by the user: "great".
- The built-in version, played by the user in the game on Linux (Proton), with the pad's volume raised by hand:
  "absolute peak" (2026-12-13). Delay was not commented on separately.
- **Not run on Windows.** Not known there: feel, delay, volume, whether Steam Input must be off.

## Limits

USB cable only. On Linux, `haptics=program` is better: PipeWire and the controller's own volume can leave the
motors at a few percent, and the mod cannot raise those from inside Proton; Haptic Vision can.

## Commands

```bash
g++ -std=c++17 -O2 -Isrc/haptics src/haptics/effects.cpp src/haptics/bejeweled_effects.cpp \
    tools/linux/render_effect.cpp -o build-linux/render_effect
python tools/linux/compare_effects.py <Haptic Vision folder> build-linux/render_effect
i686-w64-mingw32-g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static -DUNICODE -D_UNICODE -DNOMINMAX -Isrc/haptics \
    src/haptics/*.cpp tools/linux/play_messages.cpp -o build-linux/play_messages.exe -lole32 -luuid -lsetupapi
```
