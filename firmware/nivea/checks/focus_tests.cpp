#include "focus.h"
#include <Preferences.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace Focus;
namespace {
constexpr int64_t Noon = 20000LL * Day + 12 * 60 * Minute;
Record saved;
unsigned writes = 0;
bool failed = false;
bool store(const Record &record) {
    ++writes;
    if (failed)
        return false;
    saved = record;
    return true;
}

void stages() {
    const Command presets[] = {Command::Set25, Command::Set45, Command::Set60, Command::Set90};
    const unsigned minutes[] = {25, 45, 60, 90};
    for (unsigned i = 0; i < 4; ++i) {
        Timer t(store);
        t.restore(Read::Missing, {}, 0, Noon);
        assert(t.view().minutes == 45 && t.view().preset == 45);
        assert(t.command(presets[i], 0, Noon) == (i != 1));
        assert(t.view().minutes == minutes[i]);
        assert(t.command(Command::Start, 0, Noon));
        assert(t.nextWaitMs(0) == Minute && t.nextWaitMs(Minute - 1) == 1);
        assert(t.nextWaitMs(Minute) == 0);
        const auto afterStart = writes;
        t.tick(minutes[i] * Minute - 1, Noon + minutes[i] * Minute - 1);
        assert(t.view().minutes == 1 && t.view().mode == Mode::Running && writes == afterStart);
        assert(t.nextWaitMs(minutes[i] * Minute - 1) == 1);
        t.tick(minutes[i] * Minute, Noon + minutes[i] * Minute);
        assert(t.nextWaitMs(minutes[i] * Minute) == UINT32_MAX);
        assert(t.view().mode == Mode::Done && t.view().completed && t.view().rounds == 1 &&
               t.view().todayMinutes == minutes[i] && writes == afterStart + 1);
    }
    Timer t(store);
    uint32_t now = 0;
    t.restore(Read::Missing, {}, now, Noon);
    auto cmd = [&](Command action) { return t.command(action, now, Noon + now); };
    auto wait = [&](unsigned minutes) { now += minutes * Minute; t.tick(now, Noon + now); };
    assert(cmd(Command::Start));
    wait(7);
    assert(cmd(Command::Pause));
    wait(10);
    assert(t.view().minutes == 38 && t.view().todayMinutes == 7);
    assert(cmd(Command::Resume));
    wait(3);
    assert(cmd(Command::End) && t.view().todayMinutes == 10 && t.view().rounds == 0);
    assert(cmd(Command::Confirm) && t.view().phase == Phase::Work && t.view().mode == Mode::Ready);
    assert(cmd(Command::Set25));
    for (unsigned i = 1; i <= 4; ++i) {
        assert(cmd(Command::Start));
        wait(25);
        assert(t.view().rounds == i && t.view().mode == Mode::Done && !cmd(Command::Start));
        assert(cmd(Command::Confirm) && t.view().mode == Mode::Ready);
        assert(t.view().phase == (i == 4 ? Phase::LongRest : Phase::ShortRest));
        assert(t.view().minutes == (i == 4 ? 15 : 5));
        if (i == 2)
            assert(cmd(Command::Skip));
        else {
            assert(cmd(Command::Start));
            wait(1);
            assert(cmd(Command::Pause));
            wait(20);
            assert(cmd(Command::Resume));
            wait(i == 4 ? 14 : 4);
        }
        assert(t.view().mode == Mode::Done && t.view().todayMinutes == 10 + i * 25);
        assert(cmd(Command::Confirm) && t.view().phase == Phase::Work);
    }
    std::puts("PASS four durations, pause/resume, early end, four-round cycle, both breaks, skip and manual confirmation");
}

void clocks() {
    Timer t(store);
    const uint32_t boot = UINT32_MAX - Minute;
    const int64_t midnight = 20001LL * Day;
    t.restore(Read::Missing, {}, boot, midnight - 10 * Minute);
    assert(t.command(Command::Start, boot, midnight - 10 * Minute));
    t.tick(boot + 9 * Minute, midnight - Minute);
    assert(t.view().todayMinutes == 9);
    t.tick(boot + 12 * Minute, midnight + 2 * Minute);
    assert(t.view().minutes == 33 && t.view().todayMinutes == 2 && !t.view().rounds);
    t.tick(boot + 13 * Minute, midnight - 300 * Minute); // RTC correction and day reclassification
    assert(t.view().minutes == 32);
    t.tick(boot + 14 * Minute, NoWall);
    assert(t.view().minutes == 31 && !t.view().dated);
    const auto before = writes;
    t.tick(boot + 15 * Minute, NoWall);
    auto v = t.view();
    assert(v.minutes == 30 && writes == before);
    t.tick(boot + 15 * Minute + 1, NoWall);
    assert(t.view() == v); // No visible update for sub-minute progress.
    auto dailyOnly = v;
    ++dailyOnly.todayMinutes;
    assert(!(dailyOnly == v) && dailyOnly.sameRefreshState(v));
    --dailyOnly.minutes;
    assert(!dailyOnly.sameRefreshState(v));
    std::puts("PASS midnight split, RTC changes and invalid clock, millis wrap, minute-only view and no per-tick writes");
}

void recovery() {
    Timer t(store);
    t.restore(Read::Missing, {}, 0, Noon);
    assert(t.command(Command::Start, 0, Noon));
    const Record start = saved;
    t.tick(5 * Minute, Noon + 5 * Minute);
    assert(t.command(Command::Pause, 5 * Minute, Noon + 5 * Minute));
    Timer restarted(store);
    restarted.restore(Read::Found, saved, 2, Noon + 20 * Minute);
    assert(restarted.view().mode == Mode::Paused && restarted.view().minutes == 40 &&
           restarted.view().todayMinutes == 5);
    restarted.restore(Read::Found, start, 2, Noon + 9 * Minute);
    assert(restarted.view().mode == Mode::Running && restarted.view().minutes == 36 &&
           restarted.view().todayMinutes == 9);
    restarted.restore(Read::Found, start, 3, Noon + 80 * Minute);
    assert(restarted.view().mode == Mode::Done && restarted.view().rounds == 1 &&
           restarted.view().todayMinutes == 45);
    restarted.restore(Read::Found, saved, 3, Noon + 100 * Minute);
    assert(restarted.view().rounds == 1);
    restarted.restore(Read::Found, start, 3, Noon + Day);
    assert(restarted.view().mode == Mode::Done && !restarted.view().rounds &&
           !restarted.view().todayMinutes);
    const int64_t midnight = 20001LL * Day;
    restarted.restore(Read::Missing, {}, 0, midnight - 5 * Minute);
    assert(restarted.command(Command::Start, 0, midnight - 5 * Minute));
    const Record midnightStart = saved;
    restarted.restore(Read::Found, midnightStart, 0, midnight + 6 * Minute);
    assert(restarted.view().mode == Mode::Running && restarted.view().todayMinutes == 6 &&
           restarted.view().minutes == 34);
    for (int64_t wall : {NoWall, Noon - Minute}) {
        restarted.restore(Read::Found, start, 0, wall);
        assert(restarted.view().mode == Mode::Recovery && restarted.view().minutes == 45);
        restarted.tick(10 * Minute, Noon + 10 * Minute);
        assert(restarted.view().mode == Mode::Recovery && restarted.view().minutes == 45);
        assert(restarted.command(Command::Resume, 10 * Minute, Noon + 10 * Minute));
    }
    Record corrupt = start;
    corrupt.remaining ^= 1;
    restarted.restore(Read::Found, corrupt, 0, Noon);
    assert(restarted.view().storageError && restarted.view().mode == Mode::Ready);
    restarted.restore(Read::Failed, {}, 0, Noon);
    assert(restarted.view().storageError);
    failed = true;
    assert(!restarted.command(Command::Start, 0, Noon) && restarted.view().mode == Mode::Ready);
    failed = false;
    restarted.restore(Read::Found, start, 0, Noon);
    failed = true;
    assert(!restarted.command(Command::Pause, 3 * Minute, Noon + 3 * Minute) &&
           restarted.view().mode == Mode::Running && restarted.view().minutes == 42);
    restarted.tick(45 * Minute, Noon + 45 * Minute);
    assert(restarted.view().mode == Mode::Done && restarted.view().storageError);
    const auto atFinish = writes;
    restarted.tick(50 * Minute, Noon + 50 * Minute);
    assert(writes == atFinish);
    failed = false;
    std::puts("PASS restart, checkpoint replay, cross-midnight power loss, uncertain recovery, CRC rejection and write failures");
}

void nvsAdapter() {
    Record loaded;
    assert(load(loaded) == Read::Missing && !FakeNvs::writes);
    Timer t(save);
    t.restore(Read::Missing, loaded, 0, Noon);
    assert(t.command(Command::Start, 0, Noon));
    assert(FakeNvs::size == sizeof(Record) && FakeNvs::writes == 1);
    assert(load(loaded) == Read::Found);
    auto old = loaded;
    FakeNvs::writeFails = true;
    assert(!t.command(Command::Pause, Minute, Noon + Minute));
    assert(load(loaded) == Read::Found && !std::memcmp(&loaded, &old, sizeof old));
    FakeNvs::writeFails = false;
    --FakeNvs::size;
    assert(load(loaded) == Read::Failed);
    FakeNvs::openFails = true;
    assert(load(loaded) == Read::Failed && !save(old));
    std::puts("PASS Preferences adapter namespace, complete blob, bad length, open failure and failed overwrite");
}
}

int main() {
    stages();
    clocks();
    recovery();
    nvsAdapter();
    Timer running(store);
    failed = false;
    running.restore(Read::Missing, {}, 0, Noon);
    assert(running.command(Command::Start, 0, Noon));
    running.tick(Minute, Noon + Minute);
    assert(running.checkpoint(Noon + Minute));
    Timer resumed(store);
    resumed.restore(Read::Found, saved, 0, Noon + 4 * Minute);
    assert(resumed.view().minutes == 41 && resumed.view().todayMinutes == 4);
    assert(resumed.command(Command::Pause, 0, Noon + 4 * Minute));
    assert(resumed.checkpoint(Noon + 4 * Minute));
    resumed.restore(Read::Found, saved, 0, Noon + 8 * Minute);
    assert(resumed.view().mode == Mode::Paused && resumed.view().minutes == 41);
    failed = true;
    assert(!resumed.checkpoint(Noon + 8 * Minute));
    failed = false;
    assert(running.checkpoint(NoWall));
    resumed.restore(Read::Found, saved, 0, Noon);
    assert(resumed.view().mode == Mode::Recovery);
    std::puts("PASS sleep checkpoints: running, paused, failed write, invalid RTC");
}
