#pragma once
#include "gregorian_calendar.h"

class TwoWire;

struct RtcReading {
    bool valid = false;
    unsigned year=0,month=0,day=0;
    unsigned hour = 0;
    unsigned minute = 0;
    unsigned second = 0;
};

namespace Services {
inline Gregorian::Date localDate(const RtcReading &rtc) {
    if (!rtc.valid || rtc.year > Gregorian::LastYear || rtc.month > 12 || rtc.day > 31)
        return {};
    const Gregorian::Date date{int(rtc.year), int(rtc.month), int(rtc.day)};
    return Gregorian::isValidDate(date) ? date : Gregorian::Date{};
}
bool begin();
TwoWire &bus();
bool responds(TwoWire &wire, unsigned address);
RtcReading readRtc();
bool recoverRtc(uint32_t utc, int offsetMinutes);
}