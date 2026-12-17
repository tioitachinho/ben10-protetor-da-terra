#ifndef PS2_PAD_H
#define PS2_PAD_H

#include <cstddef>
#include <cstdint>

class PSPadBackend
{
public:
    PSPadBackend() = default;
    ~PSPadBackend() = default;

    bool readState(int port, int slot, uint8_t *data, size_t size);
};

// Which host gamepad (raylib index) feeds a PS2 port, or -1 for none.
// Port 0 (player 1) always gets the first gamepad found, whatever its index.
// Port 1 (player 2) gets the second gamepad found, unless F8 switched player 2 off.
int ps2xHostGamepadForPort(int port);

// F8 switches player 2 off (unplugs port 2) and on again. Polled from the pad stubs.
void ps2xPollPlayer2Key();
bool ps2xPlayer2Allowed();

#endif
