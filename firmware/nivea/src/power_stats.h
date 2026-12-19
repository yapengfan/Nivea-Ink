#pragma once
#include <stdint.h>

// Owned by loopTask. Account transitions rather than sampling on an extra
// timer. Intervals use wrapping millis(); totals extend past the first wrap.
namespace Energy {
struct Clock {
    uint32_t last = 0, mhz = 0, bursts = 0;
    uint64_t fast = 0, slow = 0, other = 0, bleOnly = 0;
    bool burst = false;

    void change(uint32_t now, uint32_t actual, bool dueToBle) {
        const uint32_t dt = now - last;
        (mhz == 240 ? fast : mhz == 80 ? slow : other) += dt;
        if (burst) bleOnly += dt;
        last = now;
        mhz = actual;
        const bool next = dueToBle && actual == 240;
        if (next && !burst) ++bursts;
        burst = next;
    }
};

enum class Link : uint8_t { Down, Advertising, Connected };
struct Radio {
    uint32_t last = 0, starts = 0, connects = 0;
    uint64_t advertising = 0, connected = 0;
    Link state = Link::Down;
    void change(uint32_t now, Link next) {
        const uint32_t dt = now - last;
        if (state == Link::Advertising) advertising += dt;
        if (state == Link::Connected) connected += dt;
        if (state != next) {
            if (next == Link::Advertising) ++starts;
            if (next == Link::Connected) ++connects;
        }
        last = now;
        state = next;
    }
};

struct Counters {
    Clock cpu;
    Radio link;
    uint64_t fullMs = 0, partialMs = 0, failedMs = 0;
    uint32_t full = 0, partial = 0, failed = 0, loops = 0;
    uint32_t lastReport = 0, samples = 0, invalid = 0;
    int minMv = 0, lastMv = 0;

    void panel(bool ok, bool region, uint32_t ms) {
        if (!ok) { ++failed; failedMs += ms; }
        else if (region) { ++partial; partialMs += ms; }
        else { ++full; fullMs += ms; }
    }
    void sample(int mv) {
        lastMv = mv;
        if (!mv) { ++invalid; return; }
        ++samples;
        if (!minMv || minMv > mv) minMv = mv;
    }
};
inline Counters &counts() {
    static Counters c;
    return c;
}
} // namespace Energy
