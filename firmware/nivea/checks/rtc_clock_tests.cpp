#include "Arduino.h"
#include "Wire.h"
#include "pcf_clock.h"
#include "clock_format.h"
#include <cassert>
#include <climits>
#include <initializer_list>

TestSerial Serial;
TwoWire Wire;
static uint32_t tick = UINT32_MAX - 500;
uint32_t millis() { return tick; }

int main() {
    using namespace Services;
    const uint32_t epoch = 1709222398; // 2024-02-29 15:59:58Z
    assert(begin());
    assert(!readRtc().valid); // Actual H716 VL + invalid calendar.
    Wire.nack = true;
    assert(!readRtc().valid && !recoverRtc(epoch, 480));
    Wire.nack = false;
    Wire.bytes = 8;
    assert(!readRtc().valid && !recoverRtc(epoch, 480));
    Wire.bytes = 9;
    Wire.reg[0] |= PcfClock::Stop;
    assert(!recoverRtc(epoch, 480));
    Wire.reg[0] = 8;
    assert(!recoverRtc(0, 480) && !recoverRtc(UINT32_MAX, 480));
    assert(!recoverRtc(epoch, 841) && !recoverRtc(epoch, -841) && !Wire.writes);
    Wire.failedWrite = true;
    assert(!recoverRtc(epoch, 480) && !readRtc().valid);
    Wire.failedWrite = false;
    assert(recoverRtc(epoch, 480) && Wire.writes == 2);
    const uint8_t expected[] = {8, 0, 0x58, 0x59, 0x23, 0x29, 4, 2, 0x24};
    assert(!memcmp(Wire.reg, expected, sizeof expected));
    assert(!readRtc().valid);
    tick += 1000;
    Wire.reg[2] = 0x59;
    assert(Sync::rtcUtc(readRtc(), 480) == int64_t(epoch + 1) * 1000);
    assert(!recoverRtc(epoch + 30, 480) && Wire.writes == 2);
    Wire.bytes = 7;
    assert(!readRtc().valid);
    Wire.bytes = 9;
    assert(readRtc().valid);
    for (auto pos : {2, 3, 4, 5, 7, 8}) {
        auto value = Wire.reg[pos];
        Wire.reg[pos] = 0x1a;
        assert(!readRtc().valid);
        Wire.reg[pos] = value;
    }
    Wire.reg[8] = 0x23; // February 29 in a non-leap year
    assert(!readRtc().valid && !recoverRtc(epoch, 480));
    Wire.reg[2] |= 0x80;
    assert(recoverRtc(epoch + 2, 480));
    tick += 1000;
    Wire.reg[2] = 1;
    auto march = readRtc();
    assert(march.valid && march.month == 3 && march.day == 1 && march.hour == 0);
    assert(Sync::rtcUtc(march, 480) == int64_t(epoch + 3) * 1000);
    Wire.reg[2] |= 0x80;
    assert(recoverRtc(epoch, -300));
    tick += 1000;
    Wire.reg[2] = 0x59;
    assert(readRtc().hour == 10 && Wire.writes == 4);
    std::puts("PASS RTC VL, STOP, NACK, short reads, write fault, BCD, leap day, offset, rollover, tick and write guard");
}
