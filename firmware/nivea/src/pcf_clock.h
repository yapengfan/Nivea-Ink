#pragma once
#include "services.h"

// PCF8563 00h..08h. Read seconds (including VL) and the rest of the
// calendar in the same transaction. Never decode a short I2C response.
namespace PcfClock {
enum class State { Io, Stopped, IntegrityLost, Invalid, Valid };
constexpr uint8_t Stop = 0x20, VoltageLow = 0x80;
struct Block {
    uint8_t control, flags, seconds, minutes, hours, day, weekday, month, year;
};
static_assert(sizeof(Block) == 9, "PCF8563 register layout");

inline unsigned decimal(uint8_t value) {
    return (value & 15) > 9 ? 100 : (value >> 4) * 10 + (value & 15);
}
inline State decode(const Block &b, RtcReading &out) {
    out = {};
    if (b.control & Stop) return State::Stopped;
    if (b.seconds & VoltageLow) return State::IntegrityLost;
    const unsigned year = decimal(b.year);
    // Preserve the existing SensorLib century convention on this board.
    RtcReading r;
    r.year = (b.month & 0x80 ? 1900 : 2000) + year;
    r.month = decimal(b.month & 0x1f);
    r.day = decimal(b.day & 0x3f);
    r.hour = decimal(b.hours & 0x3f);
    r.minute = decimal(b.minutes & 0x7f);
    r.second = decimal(b.seconds);
    r.valid = year < 100 && r.hour < 24 && r.minute < 60 && r.second < 60;
    if (!Services::localDate(r).year) return State::Invalid;
    out = r;
    return State::Valid;
}

inline uint8_t bcd(unsigned value) {
    return uint8_t((value / 10) * 16 + value % 10);
}
// Only the seven calendar registers, never alarm, timer or control bits.
inline bool encode(uint32_t utc, int offset, uint8_t (&bytes)[7]) {
    if (offset < -840 || offset > 840) return false;
    const int64_t local = int64_t(utc) + offset * 60;
    Gregorian::Date d;
    if (!Gregorian::fromDayNumber(int32_t(local / 86400), d) || d.year < 2000 || d.year > 2099)
        return false;
    bytes[0] = bcd(local % 60);
    bytes[1] = bcd(local / 60 % 60);
    bytes[2] = bcd(local / 3600 % 24);
    bytes[3] = bcd(d.day);
    bytes[4] = (int(Gregorian::weekday(d)) + 1) % 7;
    bytes[5] = bcd(d.month);
    bytes[6] = bcd(d.year % 100);
    return true;
}
} // namespace PcfClock
