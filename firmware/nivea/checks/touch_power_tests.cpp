#include "../src/touch_power.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <cstring>

struct Port {
    enum Level { Floating, High, Low } level = Floating;
    uint8_t address = 0x5D;
    int pulseCount = 0, repliesAfter = 0, bindFailures = 0, acks = 0, writes = 0;
    unsigned waitedMs = 0;
    bool accepts = true, stillAwake = true;
    int rejectWrites = 0, sleepProbes = 0;
    void driveHigh() { assert(level == Floating || level == Low); level = High; }
    void driveLow() { assert(level == Floating); level = Low; }
    void release() { assert(level != Floating); level = Floating; }
    void waitMs(unsigned ms) { assert(level != High); waitedMs += ms; }
    void waitUs(unsigned us) { assert(level == High && us >= 2000 && us <= 5000); ++pulseCount; }
    bool responds(uint8_t a) {
        if (level == Low) {
            assert(a == address && waitedMs >= 65);
            ++sleepProbes;
            return stillAwake;
        }
        assert(level == Floating);
        return pulseCount > repliesAfter && a == address;
    }
    bool bind(uint8_t a) { assert(a == address); return bindFailures-- <= 0; }
    void ackRelease() { assert(level == Floating); ++acks; }
    bool write(uint8_t a, const uint8_t *data, unsigned length) {
        const uint8_t expected[] = {0x80, 0x40, 0x05};
        assert(a == address && level == Low && length == sizeof expected);
        assert(std::memcmp(data, expected, length) == 0);
        ++writes;
        return writes > rejectWrites && accepts;
    }
};

int main() {
    for (uint8_t addr : {TouchPower::PrimaryAddress, TouchPower::AlternateAddress}) {
        Port p;
        p.address = addr;
        for (int i = 1; i <= 5; ++i) {
            const auto address = TouchPower::wake(p);
            assert(address == addr && p.acks == i * 3 && p.pulseCount == i);
            assert(TouchPower::sleep(p, address) && p.level == Port::Low && p.writes == i);
        }
        assert(p.sleepProbes == 0);
        p.accepts = false;
        assert(TouchPower::wake(p) == addr);
        bool retried;
        const auto before = p.waitedMs;
        assert(!TouchPower::sleep(p, addr, &retried) && p.level == Port::Floating);
        assert(retried && p.writes == 7 && p.sleepProbes == 1 && p.waitedMs - before == 125);
        assert(TouchPower::wake(p) == addr);

        Port transient;
        transient.address = addr;
        transient.rejectWrites = 1;
        assert(TouchPower::sleep(transient, addr, &retried));
        assert(retried && transient.writes == 2 && transient.level == Port::Low);
        assert(transient.sleepProbes == 1 && !transient.pulseCount);
        assert(TouchPower::wake(transient) == addr);

        Port uncertain;
        uncertain.address = addr;
        uncertain.stillAwake = uncertain.accepts = false;
        assert(!TouchPower::sleep(uncertain, addr, &retried));
        assert(!retried && uncertain.writes == 1 && uncertain.sleepProbes == 1);
        assert(uncertain.level == Port::Floating && uncertain.waitedMs == 65 && !uncertain.pulseCount);
    }
    Port slow;
    slow.repliesAfter = 3;
    assert(TouchPower::wake(slow) == 0x5D && slow.waitedMs >= 1000);
    Port retry;
    retry.bindFailures = 1;
    assert(TouchPower::wake(retry) == 0x5D && retry.pulseCount == 2 && retry.acks == 3);
    Port missing;
    missing.address = 0;
    assert(!TouchPower::wake(missing) && missing.level == Port::Floating);
    assert(missing.pulseCount == 4 && missing.acks == 0);
    assert(!TouchPower::sleep(missing, 0) && !TouchPower::sleep(missing, 0x51));
    assert(!missing.writes);
    std::puts("PASS GT911 sleep/wake: dual address, pulses, release ACKs, repeated cycles, late response, failed bind, bounded NACK retry, lost ACK, absent controller");
}
