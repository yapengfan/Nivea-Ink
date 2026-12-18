#include <Arduino.h>
#include <cassert>
#include <cstring>
#include <initializer_list>
#include "power_manager.h"
#include "ble_server.h"
#include "input.h"

TestSerial Serial;
namespace {
uint32_t tick, cpu, lastBle, writes, radioChanges;
bool link, radioIdle, touchIdle, rejectSet, ignoreSet;

void advance(uint32_t delta) {
    tick += delta;
    Power::update(tick);
}
void begin(uint32_t time) {
    tick = time;
    lastBle = writes = radioChanges = 0;
    cpu = 80;
    link = radioIdle = touchIdle = rejectSet = ignoreSet = false;
    Power::begin(tick);
    advance(0);
}
void bleWrite() {
    lastBle = tick;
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

int main() {
    begin(100);
    assert(mode("ACTIVE") && cpu == 240 && !touchIdle && !radioIdle);
    assert(Power::nextWaitMs(tick) == 60000);
    advance(59999);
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
    lastBle = tick; // traffic arrived during display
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
