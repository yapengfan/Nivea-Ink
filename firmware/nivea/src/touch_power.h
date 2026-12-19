#pragma once

#include <stdint.h>

// H716 has a hardwired GT911 reset. INT wakes the controller on restart. Only light sleep uses INT as an ESP wake input.
// GT911 Programming Guide Sleep mode and wakeup (p. 28).
namespace TouchPower {
constexpr uint8_t PrimaryAddress = 0x5D, AlternateAddress = 0x14;

template<class Port>
uint8_t wake(Port &port) {
    // Probe immediately on normal boots, with bounded retries for a slow
    // controller. LILYGO's example uses a fixed one-second wait on wake.
    constexpr uint16_t retryMs[] = {0, 65, 250, 700};
    for (auto backoff : retryMs) {
        if (backoff) port.waitMs(backoff);
        port.driveHigh();
        port.waitUs(3000);  // 2–5 ms, then change to floating input before I2C.
        port.release();
        port.waitMs(5);
        const uint8_t address = port.responds(PrimaryAddress) ? PrimaryAddress :
                                port.responds(AlternateAddress) ? AlternateAddress : 0;
        if (!address || !port.bind(address)) continue;
        // Read and acknowledge the first three release reports before attaching
        // the ISR. They must not become phantom taps after waking.
        for (int i = 0; i < 3; ++i) {
            port.waitMs(16);
            port.ackRelease();
        }
        return address;
    }
    return 0;
}

template<class Port>
bool sleep(Port &port, uint8_t address, bool *retried = nullptr) {
    if (retried) *retried = false;
    if (address != PrimaryAddress && address != AlternateAddress) return false;
    port.driveLow();
    port.waitMs(5);
    const uint8_t command[] = {0x80, 0x40, 0x05};
    if (port.write(address, command, sizeof command)) return true;
    // A lost ACK can also mean the device has already gone to sleep.
    // Keep INT low for >58 ms. Only retry once if the bound address
    // still responds. Never send a wake pulse or scan the shared bus.
    port.waitMs(60);
    if (port.responds(address)) {
        if (retried) *retried = true;
        if (port.write(address, command, sizeof command)) return true;
        port.waitMs(60);
    }
    // An unacknowledged command must not leave the host driving a live IRQ.
    port.release();
    return false;
}
} // namespace TouchPower
