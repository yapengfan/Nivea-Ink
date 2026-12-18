#include "services.h"
#include "clock_format.h"
#include "pcf_clock.h"

#include <Arduino.h>
#include <Wire.h>
#include <utilities.h>

namespace {
using PcfClock::State;
constexpr uint8_t RtcAddress = 0x51;
bool busReady = false;
int64_t verifying = Sync::UnknownTime;
uint32_t writtenAt = 0;

State sample(RtcReading &out) {
    out = {};
    if (!busReady) return State::Io;
    // SensorLib's getDateTime() does not expose partial reads. Use a single
    // checked burst instead. A failed probe does not disable all later reads.
    PcfClock::Block block{};
    Wire.beginTransmission(RtcAddress);
    Wire.write(uint8_t(0));
    if (Wire.endTransmission(false) ||
        Wire.requestFrom(RtcAddress, uint8_t(sizeof block)) != sizeof block)
        return State::Io;
    auto *raw = reinterpret_cast<uint8_t *>(&block);
    for (unsigned i = 0; i < sizeof block; ++i) {
        int next = Wire.read();
        if (next < 0) return State::Io;
        raw[i] = uint8_t(next);
    }
    return PcfClock::decode(block, out);
}
}

bool Services::begin()
{
    busReady = Wire.begin(BOARD_SDA, BOARD_SCL);
    Serial.printf("[I2C] %s\n", busReady ? "ready" : "unavailable");
    return busReady;
}

TwoWire &Services::bus()
{
    return Wire;
}

bool Services::responds(TwoWire &wire, unsigned address)
{
    wire.beginTransmission(static_cast<uint8_t>(address));
    return wire.endTransmission() == 0;
}

RtcReading Services::readRtc()
{
    RtcReading r;
    const State state = sample(r);
    if (verifying != Sync::UnknownTime) {
        // Do not publish a write as valid time until a subsequent tick.
        const auto now = Sync::rtcUtc(r, 0);
        if (now <= verifying) return {};
        const auto elapsed = uint32_t(millis() - writtenAt);
        if (now - verifying > elapsed + 1500LL || now - verifying + 1500 < elapsed) return {};
        verifying = Sync::UnknownTime;
        Serial.println("[RTC] recovery tick verified");
    }
    static const char *const names[] = {"i2c", "stopped", "voltage-low", "invalid", "valid"};
    static int previous = -1;
    if (previous != int(state)) {
        previous = int(state);
        if (r.valid)
            Serial.printf("[RTC] state=valid local=%04u-%02u-%02uT%02u:%02u:%02u\n",
                          r.year, r.month, r.day, r.hour, r.minute, r.second);
        else
            Serial.printf("[RTC] state=%s\n", names[previous]);
    }
    return r;
}

bool Services::recoverRtc(uint32_t utc, int offset)
{
    // USB maintenance only. Never use a cached business packet as a time source.
    RtcReading r;
    uint8_t calendar[7];
    if (!PcfClock::encode(utc, offset, calendar) || sample(r) != State::IntegrityLost)
        return false;
    // A partial transfer may have cleared VL alone. Fail closed even if the
    // remaining old bytes happen to form a plausible date.
    verifying = (int64_t(utc) + offset * 60) * 1000;
    writtenAt = millis();
    Wire.beginTransmission(RtcAddress);
    Wire.write(uint8_t(0x02));
    const size_t count = Wire.write(calendar, sizeof calendar);
    if (Wire.endTransmission() || count != sizeof calendar || sample(r) != State::Valid)
        return false;
    const auto delta = Sync::rtcUtc(r, offset) - int64_t(utc) * 1000;
    if (delta < 0 || delta > 1000) return false;
    verifying = Sync::rtcUtc(r, 0);
    writtenAt = millis();
    return true;
}
