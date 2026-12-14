#pragma once

// Board events for controller haptics, sent as short text messages over UDP to this
// computer only (127.0.0.1). A separate program turns them into vibration; see
// docs/haptics.md. Nothing is sent unless haptics=on in settings.ini.

// Called from a fast window timer, on the game's own thread. Only reads the game.
void HapticsTick();
