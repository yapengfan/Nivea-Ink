#pragma once
#include <cstdint>
#include "deadline.h"

namespace Focus {
constexpr uint32_t Minute = 60000;
constexpr uint32_t Day = 24 * 60 * Minute;
constexpr int64_t NoWall = INT64_MIN;
enum class Phase : uint8_t { Work, ShortRest, LongRest };
constexpr unsigned phaseMinutes(Phase phase, unsigned preset) {
    return phase == Phase::Work ? preset : phase == Phase::ShortRest ? 5u : 15u;
}
enum class Mode : uint8_t { Ready, Running, Paused, Done, Recovery };
enum class Command { None, Set25, Set45, Set60, Set90, Start, Pause, Resume, End, Skip, Confirm };
enum class Read { Missing, Found, Failed };

struct Record {
    int64_t checkpoint = NoWall;
    uint32_t magic = 0x464F4353, remaining = 45 * Minute, todayMs = 0;
    int32_t day = INT32_MIN;
    uint32_t todayRounds = 0;
    uint8_t preset = 45, cycle = 0;
    Mode mode = Mode::Ready;
    Phase phase = Phase::Work;
    uint8_t completed = 0, version = 1;
    uint16_t reserved = 0;
    uint32_t checksum = 0;
};
static_assert(sizeof(Record) == 40, "FOCUS NVS layout v1");

struct View {
    Phase phase = Phase::Work;
    Mode mode = Mode::Ready;
    unsigned preset = 45, minutes = 45, todayMinutes = 0, rounds = 0;
    bool dated = false, completed = false, storageError = false;
    bool sameControls(const View &other) const;
    bool sameRefreshState(const View &other) const;
    bool operator==(const View &other) const;
};

class Timer {
  public:
    using Save = bool (*)(const Record &);
    explicit Timer(Save save) : save_(save) {}
    void restore(Read status, const Record &record, uint32_t now, int64_t wall);
    void tick(uint32_t now, int64_t wall);
    bool command(Command action, uint32_t now, int64_t wall);
    View view() const;
    uint32_t nextWaitMs(uint32_t now) const {
        if (state_.mode != Mode::Running || !state_.remaining) return UINT32_MAX;
        // Ceiling-minute display and completion both advance at this boundary.
        return Deadline::after(now, last_, (state_.remaining - 1) % Minute + 1);
    }
    bool checkpoint(int64_t wall);

  private:
    Record state_;
    Save save_;
    uint32_t last_ = 0;
    bool dated_ = false, storageError_ = false;
    void advance(uint64_t elapsed, int64_t wall);
    bool persist(Record &record, int64_t wall);
};

Read load(Record &record);
bool save(const Record &record);
} // namespace Focus
