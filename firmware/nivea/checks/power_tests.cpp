#include <Arduino.h>
#include <cassert>
#include <cstring>
#include <initializer_list>
#include "power_manager.h"
#include "ble_server.h"
#include "input.h"
#include "radio_policy.h"

TestSerial Serial;
namespace {
uint32_t tick, cpu, lastBle, bulk, writes, radioChanges;
bool link, radioIdle, touchIdle, rejectSet, ignoreSet;

void advance(uint32_t delta) {
    tick += delta;
    Power::update(tick);
}
void begin(uint32_t time) {
    tick = time;
    lastBle = bulk = writes = radioChanges = 0;
    cpu = 80;
    link = radioIdle = touchIdle = rejectSet = ignoreSet = false;
    Power::begin(tick);
    advance(0);
}
void bleWrite() {
    lastBle = bulk = tick;
    Power::update(tick);
}
bool mode(const char *name) { return !std::strcmp(name, Power::modeLabel()); }
}

uint32_t millis() { return tick; }
uint32_t getCpuFrequencyMhz() { return cpu; }
bool setCpuFrequencyMhz(uint32_t target) {
    ++writes;
    if (rejectSet) return false;
    if (!ignoreSet) cpu = target;
    return true;
}
void Input::setLowPower(bool enabled) { touchIdle = enabled; }
void BleServer::setLowPower(bool enabled) { ++radioChanges; radioIdle = enabled; }
bool BleServer::connected() { return link; }
uint32_t BleServer::lastActivityMs() { return lastBle; }
uint32_t BleServer::lastBulkMs() { return bulk; }

#if defined(NIVEA_AUTO_PM)
static bool inhibit, leased;
namespace AutoSleep {
void begin() { leased = inhibit = false; }
bool requestFast(bool high) {
    if (rejectSet && high) return false;
    leased = high;
    return true;
}
void setInteractive(bool active) { inhibit = active; }
}
int main() {
    for (const auto t : {0u, UINT32_MAX - 1500u}) {
        begin(t);
        assert(inhibit && !leased && !touchIdle && Power::nextWaitMs(tick) == 5000);
        link = true;
        advance(4999);
        assert(inhibit && !touchIdle && Power::nextWaitMs(tick) == 1);
        advance(1);
        assert(!leased && !inhibit && touchIdle && !radioIdle && mode("ACTIVE"));
        assert(Power::nextWaitMs(tick) == 7000);
        bleWrite(); // expires before discovery, no intermediate radio notification
        assert(Power::nextWaitMs(tick) == 7000);
        advance(7000);
        assert(radioIdle && mode("ACTIVE"));
        bleWrite();
        assert(!radioIdle && touchIdle && !inhibit && !leased);
        assert(Power::noteWork(tick) && leased);
        advance(2000);
        assert(!leased && !radioIdle);
        advance(500);
        assert(radioIdle && !inhibit && !leased);
        advance(45500);
        assert(mode("CONNECTED_IDLE"));
        lastBle = tick;
        advance(0);
        assert(!leased && radioIdle && touchIdle);
        assert(Power::nextWaitMs(tick) == UINT32_MAX);
        advance(1000);
        assert(mode("CONNECTED_IDLE"));
        bleWrite();
        assert(Power::nextWaitMs(tick) == 2500);
        advance(2500);
        assert(radioIdle);
        rejectSet = true;
        assert(!Power::noteWork(tick) && !leased);
        advance(0);
        rejectSet = false;
        Power::noteUserActivity(tick);
        assert(!leased && inhibit && !touchIdle && !radioIdle);
        link = false;
        advance(12000);
        assert(touchIdle && !inhibit && radioIdle && !leased);
        advance(48000);
        assert(mode("DISCONNECTED_STANDBY") && Power::nextWaitMs(tick) == UINT32_MAX);
    }
    std::puts("PASS AUTO_PM MAX lease, interaction, offline advertising, GAP, BLE writes, rollback and wrap");
}
#else
int main() {
    assert(!RadioPolicy::bulk(1, 5000, 100));
    assert(RadioPolicy::bulk(2, 5000, 100));
    assert(RadioPolicy::bulk(1, 5, UINT32_MAX - 90));
    RadioPolicy::GapReview gap;
    assert(!gap.check(100, true, 12));
    assert(!gap.check(5100, true, 156)); // normal late negotiation
    assert(!gap.check(5200, false, 12));
    assert(!gap.check(6000, true, 12));
    assert(gap.check(11000, true, 12));
    assert(!gap.check(15000, true, 12));
    gap.start();
    assert(!gap.check(16000, true, 12) && !gap.check(21000, true, 12));
    gap.start();
    assert(!gap.check(UINT32_MAX - 3000, true, 12) && gap.check(2000, true, 12));
    std::puts("PASS GAP settled, mismatch, rate limit, wrap, bulk detection");
    begin(100);
    assert(mode("ACTIVE") && cpu == 240 && !touchIdle && !radioIdle);
    assert(Power::nextWaitMs(tick) == 60000);
    advance(11999);
    assert(!radioIdle);
    advance(1);
    assert(radioIdle && cpu == 240);
    advance(47999);
    assert(cpu == 240 && Power::nextWaitMs(tick) == 1);
    advance(1);
    assert(mode("DISCONNECTED_STANDBY") && cpu == 80 && touchIdle && radioIdle);
    assert(Power::nextWaitMs(tick) == UINT32_MAX);
    link = true;
    bleWrite();
    assert(cpu == 240 && !radioIdle && Power::nextWaitMs(tick) == 500);
    advance(499);
    assert(cpu == 240);
    const auto bursts = radioChanges;
    for (int i = 0; i < 60; ++i) {
        bleWrite();
        advance(250);
        assert(cpu == 240 && !radioIdle && radioChanges == bursts);
    }
    advance(250);
    assert(mode("CONNECTED_IDLE") && cpu == 80 && !radioIdle);
    assert(Power::nextWaitMs(tick) == 2000);
    advance(1999);
    assert(!radioIdle);
    advance(1);
    assert(radioIdle && cpu == 80 && Power::nextWaitMs(tick) == UINT32_MAX);
    std::puts("PASS 60 s user deadline, continuous writes, split CPU and BLE deadlines");

    const auto quiet = radioChanges;
    lastBle = tick;
    advance(0);
    assert(radioIdle && Power::nextWaitMs(tick) == 100 && cpu == 240);
    advance(100);
    assert(radioChanges == quiet && radioIdle && cpu == 80);
    std::puts("PASS 12 s fast advertising and isolated write with no GAP renegotiation");

    const auto previous = radioChanges;
    for (uint32_t duration : {20u, 681u, 1780u, 3200u}) {
        assert(Power::noteWork(tick));
        tick += duration; // synchronous waveform, no application yield
        assert(cpu == 240 && radioIdle && touchIdle && Power::nextWaitMs(tick) == 0);
        advance(0);
        assert(cpu == 80 && radioIdle && touchIdle && radioChanges == previous);
    }
    assert(Power::noteWork(tick));
    tick += 1000;
    lastBle = bulk = tick; // traffic arrived during display
    advance(1);
    assert(cpu == 240 && !radioIdle);
    Power::noteUserActivity(tick);
    advance(59999);
    assert(cpu == 240 && !touchIdle && !radioIdle);
    advance(1);
    assert(cpu == 80 && touchIdle && radioIdle);
    std::puts("PASS 240 MHz panel guard and release without changing idle radio, BLE overlap and user wake");

    rejectSet = true;
    assert(!Power::noteWork(tick));
    assert(cpu == 80);
    advance(0);
    ignoreSet = true;
    rejectSet = false;
    assert(!Power::noteWork(tick)); // backend reports success, actual frequency still low
    Power::noteUserActivity(tick);
    const auto attempts = writes;
    advance(999);
    assert(cpu == 80 && writes == attempts && Power::nextWaitMs(tick) == 1);
    ignoreSet = false;
    advance(1);
    assert(cpu == 240 && writes == attempts + 1);
    std::puts("PASS frequency request failure, readback mismatch and bounded retry");

    begin(UINT32_MAX - 59900);
    advance(60000);
    assert(cpu == 80);
    advance(UINT32_MAX - 59999);
    assert(cpu == 80 && Power::nextWaitMs(tick) == UINT32_MAX);
    tick = UINT32_MAX - 99;
    link = true;
    bleWrite();
    advance(499);
    assert(cpu == 240 && !radioIdle);
    advance(1);
    assert(cpu == 80 && !radioIdle);
    advance(2000);
    assert(radioIdle);
    advance(UINT32_MAX - 2499);
    assert(cpu == 80 && radioIdle);
    std::puts("PASS millis rollover for user, CPU and BLE with no stale reactivation");
}
#endif
