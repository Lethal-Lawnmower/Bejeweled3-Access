# Haptics (first version, 2026-12-13)

With `haptics=on` in `settings.ini` the mod sends board events as short text messages over
UDP to 127.0.0.1 port 47803. They never leave the computer, and nothing is sent when the
setting is off (the default). Another program turns them into vibration. The first is the
user's Haptic Vision project: `./haptic-vision bejeweled`.

The message list is at the top of `src/mod/haptics.cpp`. `HapticsTick` runs every 15 ms on
the game's thread, reads the same fields as `board_access.cpp`, and compares two readings:
a gem id that is gone was cleared; a fall speed that returned to 0 is a landing. It never
writes to the game.

Evidence: built and loaded in the game under Proton; the socket opened. The user played
with it and said the haptics were "great" (2026-12-13). Windows: not built or tested.
