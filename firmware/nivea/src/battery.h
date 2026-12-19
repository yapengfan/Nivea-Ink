#pragma once
#include <algorithm>
#include <stdint.h>
#include "deadline.h"

namespace Battery {
enum class Level { Unknown, Normal, Low, Critical };
struct Reading {
    int mv, percent;
    constexpr Reading(int voltage = 0, int charge = -1) : mv(voltage), percent(charge) {}
    Level level() const {
        if (percent < 0) return Level::Unknown;
        if (percent <= 5) return Level::Critical;
        return percent <= 20 ? Level::Low : Level::Normal;
    }
    bool needsRefresh(const Reading &shown) const {
        return level() != shown.level() || percent - shown.percent >= 2 || shown.percent - percent >= 2;
    }
};

// Approximate resting voltage for a single 4.2 V LiPo, not a fuel gauge.
inline Reading estimate(int mv) {
    if (mv < 2500 || mv > 4350) return {};
    constexpr Reading curve[] = {{3200,0}, {3450,5}, {3600,10}, {3700,20}, {3750,30},
                                 {3800,45}, {3850,60}, {3950,75}, {4050,88}, {4200,100}};
    Reading lo = curve[0];
    if (mv <= lo.mv) return {mv, 0};
    for (auto hi : curve) {
        if (mv <= hi.mv) {
            const int span = hi.mv - lo.mv;
            return {mv, lo.percent + ((mv - lo.mv) * (hi.percent - lo.percent) + span / 2) / span};
        }
        lo = hi;
    }
    return {mv, 100};
}
inline Reading filter(int (&samples)[11]) {
    std::sort(samples, samples + 11);
    if (samples[8] - samples[2] > 40) return {};
    int sum = 0;
    for (int i = 2; i <= 8; ++i) sum += samples[i];
    return estimate((sum * 2 + 3) / 7);
}
inline uint32_t nextWaitMs(uint32_t now, uint32_t last, uint32_t panelOff) {
    return Deadline::both(Deadline::after(now, last, 60000), Deadline::after(now, panelOff, 1500));
}
// A normal minute sample may join a slightly later RTC tick. Do not
// extend an overdue sample or sample early during panel settling.
constexpr uint32_t alignWait(uint32_t sample, uint32_t rtc) {
    return sample && rtc > sample && rtc - sample <= 250 ? rtc : sample;
}
inline bool due(uint32_t now, uint32_t last, uint32_t panelOff) {
    return !nextWaitMs(now, last, panelOff);
}
Reading sample();
}
