#pragma once
#include "battery.h"

// H716 V2.4 measures VBAT, not VBUS or charger status. These are application
// load limits on the existing voltage curve, not cell protection thresholds.
namespace Recovery {
constexpr int StopMv = 3450;
constexpr int ResumeMv = 3600;
constexpr int EmptyMv = 3200;
constexpr unsigned LastStage = 4;

inline bool low(Battery::Reading r) {
    return r.level() != Battery::Level::Unknown && r.mv <= StopMv;
}

// Reuse the minute sample. Only a low result incurs two extra, separate
// filtered measurements. Never treat a missing conversion as zero volts.
template<class ReadAgain>
bool confirmLow(Battery::Reading &reading, ReadAgain again) {
    if (!low(reading)) return false;
    for (unsigned i = 0; i < 2; ++i) {
        reading = again();
        if (!low(reading)) return false;
    }
    return true;
}

// During recovery do not start radio, panel or storage on a rebound spike.
// An ordinary boot with no measurable battery still supports USB-only use.
template<class ReadAgain>
bool holdBoot(Battery::Reading &reading, bool recovering, bool cold, ReadAgain again) {
    // A true loss of power also loses the RTC latch. Require headroom on a
    // cold start; an intentional key wake keeps the running threshold.
    if (!recovering) {
        if (!cold) return confirmLow(reading, again);
        if (reading.level() == Battery::Level::Unknown || reading.mv >= ResumeMv) return false;
        reading = again();
    }
    for (unsigned i = 0; i < 3; ++i) {
        if (reading.mv < ResumeMv || reading.level() == Battery::Level::Unknown) return true;
        if (i != 2) reading = again();
    }
    return false;
}

// Only low-voltage sleep has an RTC timer. Back off when no charger arrives.
inline unsigned nextStage(unsigned previous, int mv) {
    if (mv <= EmptyMv || previous >= LastStage) return LastStage;
    return previous + 1;
}
inline uint32_t retrySeconds(unsigned stage) {
    if (stage == 0) return 0; // Manual shutdown remains key-only.
    // Keep the diagnostic stages, but never wait over five minutes to recheck VBAT.
    return stage == 1 ? 120 : 300;
}
}
