#pragma once
#include <stdint.h>

// Set to 0 to omit field diagnostics without changing scheduler behaviour.
#ifndef NIVEA_POWER_TRACE
#define NIVEA_POWER_TRACE 1
#endif

// No new timer. The existing minimum of input, RTC, BLE, Focus, display,
// battery and backoff deadlines is the upper bound for this RTOS wait.
namespace AutoSleep {
template<class Port>
void wait(Port &p, uint32_t ms) {
    if (ms < 5 || !p.idle() || p.usb() || p.supply()) {
        p.block(ms);
        return;
    }
    if (!p.arm()) {
        // Pending input or a failed GPIO handoff: keep the original
        // polling fallback while blocking with the sleep veto held.
        p.block(ms > 250 ? 250 : ms);
        return;
    }
    // Both level wake inputs are live before making tickless idle possible.
    // IRQ queues, rather than the notification itself, own user input.
    if (p.allow()) {
        p.block(ms);
        p.prevent();
    } else {
        p.disarm();
        p.block(ms);
        return;
    }
    p.disarm();
}

#if defined(NIVEA_AUTO_PM)
void begin();
void setInteractive(bool active);
bool requestFast(bool fast);
void waitForWork(uint32_t ms);
void report();
void shutdown();
#endif
}
