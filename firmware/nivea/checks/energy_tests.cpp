#include <cassert>
#include <cstdio>
#include "power_stats.h"

int main() {
    Energy::Counters c;
    c.cpu.change(50, 240, false);
    c.cpu.change(60050, 80, false);
    c.cpu.change(62050, 240, true);
    c.cpu.change(62550, 240, false);
    c.cpu.change(63550, 80, false);
    assert(c.cpu.fast == 61500 && c.cpu.slow == 2000 && c.cpu.other == 50);
    assert(c.cpu.bleOnly == 500 && c.cpu.bursts == 1);
    c.cpu.change(UINT32_MAX, 80, false);
    c.cpu.change(100, 80, false);
    assert(c.cpu.slow + c.cpu.fast + c.cpu.other == (1ULL<<32) + 100);
    using Energy::Link;
    c.link.change(10, Link::Advertising);
    c.link.change(15, Link::Advertising);
    c.link.change(50, Link::Connected);
    c.link.change(1050, Link::Down);
    assert(c.link.advertising == 40 && c.link.connected == 1000);
    assert(c.link.starts == 1 && c.link.connects == 1);
    c.sample(4110); c.sample(0); c.sample(3760); c.sample(3900);
    assert(c.samples == 3 && c.invalid == 1 && c.minMv == 3760 && c.lastMv == 3900);
    c.panel(true, true, 681); c.panel(false, false, 320); c.panel(true, false, 1949);
    assert(c.partialMs == 681 && c.failedMs == 320 && c.fullMs == 1949);
    std::puts("PASS residency, BLE attribution, millis wrap, link, battery, partial/full/failure");
}
