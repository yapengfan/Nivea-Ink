#include <cassert>
#include <cstdio>
#include "power_stats.h"
#include "power_recovery.h"

static void recovery() {
    using Battery::estimate;
    unsigned reads = 0;
    auto invalid = [&]() { ++reads; return Battery::Reading{}; };
    auto good = [&]() { ++reads; return estimate(3600); };
    auto low = [&]() { ++reads; return estimate(3450); };
    auto r = estimate(3451);
    assert(!Recovery::confirmLow(r, low) && reads == 0);
    r = {};
    assert(!Recovery::confirmLow(r, low) && reads == 0);
    r = estimate(3450);
    assert(!Recovery::confirmLow(r, good) && reads == 1 && r.mv == 3600);
    r = estimate(3350);
    assert(!Recovery::confirmLow(r, invalid) && reads == 2);
    r = estimate(3450);
    assert(Recovery::confirmLow(r, low) && reads == 4);

    // USB-only board / unavailable ADC, ordinary vs. protected.
    reads = 0;
    r = {};
    assert(!Recovery::holdBoot(r, false, true, low) && reads == 0);
    assert(Recovery::holdBoot(r, true, false, good) && reads == 0);
    r = estimate(3599);
    assert(Recovery::holdBoot(r, true, false, good) && reads == 0);
    assert(!Recovery::holdBoot(r, false, false, low) && reads == 0);
    assert(Recovery::holdBoot(r, false, true, low) && reads == 1);
    assert(Recovery::holdBoot(r, false, true, invalid) && reads == 2);
    r = estimate(3400);
    unsigned spike = 0;
    assert(Recovery::holdBoot(r, false, true, [&]() {
        return estimate(++spike == 1 ? 3650 : 3420);
    }) && spike == 2);
    r = estimate(4200);
    assert(!Recovery::holdBoot(r, false, true, invalid) && reads == 2);
    assert(Recovery::holdBoot(r, true, false, invalid) && reads == 3);
    r = estimate(3600);
    assert(!Recovery::holdBoot(r, true, false, good) && reads == 5);
    unsigned count = 0;
    assert(Recovery::holdBoot(r, true, false, [&]() {
        return estimate(++count == 1 ? 3700 : 3599);
    }) && count == 2);

    unsigned stage = 0;
    assert(Recovery::retrySeconds(stage) == 0); // manual shutdown
    for (auto seconds : {120u, 300u, 300u, 300u, 300u}) {
        stage = Recovery::nextStage(stage, 3430);
        assert(Recovery::retrySeconds(stage) == seconds);
    }
    assert(stage == Recovery::LastStage);
    assert(Recovery::retrySeconds(Recovery::nextStage(0, 3200)) == 300);
    assert(Recovery::retrySeconds(Recovery::nextStage(1, 0)) == 300);
    assert(Recovery::retrySeconds(Recovery::LastStage + 1) == 300);
    std::puts("PASS low-voltage confirmation, invalid ADC, cold/EXT0/recovery gates, rebound and 120/300s retry cap");
}

int main() {
    recovery();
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
