#ifndef PS2X_EE_INTERRUPT_WAIT_H
#define PS2X_EE_INTERRUPT_WAIT_H

#include <cstdint>

// EeScheduler::waitExternal with this type (token 0) wakes every time a guest interrupt handler
// or GS VSync callback returns: for a guest loop that polls a flag such a handler clears.
inline constexpr uint32_t kEeInterruptWaitType = 0x494E5452u;

#endif
