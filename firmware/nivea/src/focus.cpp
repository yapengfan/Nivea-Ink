#include "focus.h"
#include <algorithm>
#include <cstddef>

namespace Focus {
namespace {
uint32_t crc(const Record &record) {
    const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
    uint32_t value = ~0u;
    for (size_t i = 0; i < offsetof(Record, checksum); ++i) {
        value ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ (0xEDB88320u & (0u - (value & 1u)));
    }
    return ~value;
}

bool presetAllowed(unsigned minutes) {
    return minutes == 25 || minutes == 45 || minutes == 60 || minutes == 90;
}

uint32_t duration(const Record &r) {
    return Minute * phaseMinutes(r.phase, r.preset);
}

int32_t civilDay(int64_t wall) {
    const auto day = wall / Day;
    return int32_t(day - (wall % Day < 0));
}

bool valid(const Record &r) {
    return r.magic == Record{}.magic && r.version == 1 && !r.reserved && r.checksum == crc(r) &&
           presetAllowed(r.preset) && r.cycle < 4 && r.mode <= Mode::Recovery &&
           r.phase <= Phase::LongRest && r.completed <= 1 && r.todayMs <= Day &&
           r.remaining <= duration(r) && (r.mode == Mode::Done || r.remaining > 0) &&
           (r.mode != Mode::Ready || r.remaining == duration(r)) &&
           (r.mode == Mode::Done || !r.completed) &&
           (r.checkpoint == NoWall || (r.checkpoint >= -719162LL * Day &&
                                       r.checkpoint < 2932897LL * Day));
}
} // namespace

bool View::sameControls(const View &other) const {
    return phase == other.phase && mode == other.mode && preset == other.preset;
}

bool View::sameRefreshState(const View &other) const {
    return sameControls(other) && minutes == other.minutes && rounds == other.rounds &&
           dated == other.dated && completed == other.completed &&
           storageError == other.storageError;
}

bool View::operator==(const View &other) const {
    return sameRefreshState(other) && todayMinutes == other.todayMinutes;
}

bool Timer::persist(Record &record, int64_t wall) {
    record.checkpoint = wall;
    record.checksum = crc(record);
    storageError_ = !save_ || !save_(record);
    return !storageError_;
}

bool Timer::checkpoint(int64_t wall) {
    // Do not overwrite an unreadable NVS record with the default idle state.
    if (state_.mode == Mode::Ready) return true;
    return persist(state_, wall);
}

void Timer::restore(Read status, const Record &record, uint32_t now, int64_t wall) {
    last_ = now;
    state_ = {};
    storageError_ = status == Read::Failed || (status == Read::Found && !valid(record));
    if (status == Read::Found && !storageError_)
        state_ = record;
    uint64_t elapsed = 0;
    if (state_.mode == Mode::Running) {
        if (wall == NoWall || state_.checkpoint == NoWall || wall < state_.checkpoint) {
            state_.mode = Mode::Recovery;
            advance(0, wall);
            persist(state_, wall);
            return;
        }
        elapsed = uint64_t(wall - state_.checkpoint);
    }
    advance(elapsed, wall);
}

void Timer::advance(uint64_t elapsed, int64_t wall) {
    dated_ = wall != NoWall;
    if (dated_) {
        const auto day = civilDay(wall);
        if (state_.day != day) {
            state_.day = day;
            state_.todayMs = state_.todayRounds = 0;
        }
    }
    if (state_.mode != Mode::Running || !elapsed)
        return;
    const uint32_t used = uint32_t(std::min<uint64_t>(elapsed, state_.remaining));
    const bool work = state_.phase == Phase::Work;
    const int64_t end = dated_ ? wall - int64_t(elapsed - used) : NoWall;
    if (dated_ && work) {
        const auto begin = std::max(end - used, int64_t(state_.day) * Day);
        if (end > begin)
            state_.todayMs = uint32_t(std::min<int64_t>(Day, state_.todayMs + end - begin));
    }
    state_.remaining -= used;
    if (state_.remaining)
        return;
    state_.mode = Mode::Done;
    state_.completed = true;
    if (work) {
        state_.cycle = (state_.cycle + 1) % 4;
        if (dated_ && civilDay(end) == state_.day && state_.todayRounds < UINT32_MAX)
            ++state_.todayRounds;
    }
    // Stop at zero even if storage fails. A reboot can replay the last committed checkpoint.
    persist(state_, wall);
}

void Timer::tick(uint32_t now, int64_t wall) {
    const uint32_t elapsed = now - last_;
    last_ = now;
    advance(elapsed, wall);
}

bool Timer::command(Command action, uint32_t now, int64_t wall) {
    tick(now, wall);
    auto next = state_;
    switch (action) {
    case Command::Set25: case Command::Set45: case Command::Set60: case Command::Set90: {
        if (next.phase != Phase::Work || next.mode != Mode::Ready)
            return false;
        const uint8_t minutes[] = {25, 45, 60, 90};
        const auto preset = minutes[unsigned(action) - unsigned(Command::Set25)];
        if (preset == next.preset)
            return false;
        next.preset = preset;
        next.remaining = duration(next);
        break;
    }
    case Command::Start:
        if (next.mode != Mode::Ready)
            return false;
        next.mode = Mode::Running;
        break;
    case Command::Pause:
        if (next.mode != Mode::Running)
            return false;
        next.mode = Mode::Paused;
        break;
    case Command::Resume:
        if (next.mode != Mode::Paused && next.mode != Mode::Recovery)
            return false;
        next.mode = Mode::Running;
        break;
    case Command::End:
        if (next.phase != Phase::Work ||
            (next.mode != Mode::Running && next.mode != Mode::Paused && next.mode != Mode::Recovery))
            return false;
        next.mode = Mode::Done;
        break;
    case Command::Skip:
        if (next.phase == Phase::Work || next.mode == Mode::Done)
            return false;
        next.mode = Mode::Done;
        break;
    case Command::Confirm:
        if (next.mode != Mode::Done)
            return false;
        next.phase = next.phase == Phase::Work && next.completed ?
            (next.cycle ? Phase::ShortRest : Phase::LongRest) : Phase::Work;
        next.mode = Mode::Ready;
        next.completed = false;
        next.remaining = duration(next);
        break;
    case Command::None:
        return false;
    }
    if (!persist(next, wall))
        return false;
    state_ = next;
    return true;
}

View Timer::view() const {
    View result;
    result.phase = state_.phase;
    result.mode = state_.mode;
    result.preset = state_.preset;
    result.minutes = (state_.remaining + Minute - 1) / Minute;
    result.todayMinutes = dated_ ? state_.todayMs / Minute : 0;
    result.rounds = dated_ ? state_.todayRounds : 0;
    result.dated = dated_;
    result.completed = state_.completed;
    result.storageError = storageError_;
    return result;
}
} // namespace Focus
