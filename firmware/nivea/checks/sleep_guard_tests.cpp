#include "../src/sleep_guard.h"
#include <cassert>
#include <cstdio>
#include <string>

struct Model {
    std::string path;
    bool active = false, cable = false, powered = false, levelsOk = true, releaseOk = true;
    bool awake = true, armed = false;
    uint32_t waitMs = 0;
    bool idle() const { return !active; }
    bool usb() const { return cable; }
    bool supply() const { return powered; }
    bool arm() { assert(awake); path += 'A'; return armed = levelsOk; }
    bool allow() {
        assert(awake && armed);
        path += 'U';
        awake = !releaseOk;
        return releaseOk;
    }
    void block(uint32_t ms) {
        assert(awake != armed);
        waitMs = ms;
        path += 'W';
    }
    void prevent() { assert(!awake && armed); awake = true; path += 'L'; }
    void disarm() { assert(awake && armed); armed = false; path += 'D'; }
    void test(uint32_t ms, const char *expected) {
        path.clear();
        AutoSleep::wait(*this, ms);
        assert(waitMs == ms && path == expected && awake && !armed);
    }
};

int main() {
    Model m;
    for (auto ms : {0, 1, 3, 4}) m.test(ms, "W");
    for (auto ms : {5, 35, 50, 155, 250, 1000}) m.test(ms, "AUWLD");
    m.active = true;
    m.test(250, "W");
    m.active = false; m.cable = true;
    m.test(250, "W");
    m.cable = false; m.powered = true;
    m.test(250, "W");
    m.powered = false; m.levelsOk = false;
    m.test(250, "AW");
    m.path.clear();
    AutoSleep::wait(m, 1000);
    assert(m.waitMs==250 && m.path=="AW" && m.awake && !m.armed);
    m.levelsOk = true; m.releaseOk = false;
    m.test(250, "AUDW");
    m.releaseOk = true;
    for (int i = 0; i < 10000; ++i) m.test(250, "AUWLD");
    std::puts("PASS automatic PM guard: USB, PM failure, EPD, idle, active, IRQ veto, original deadline, 10000 balanced waits");
}
