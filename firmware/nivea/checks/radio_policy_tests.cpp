// Offline check of the BLE mailbox hint and healthy-advertising watchdog.
// No ESP, NimBLE or radio required. Compile with assertions enabled.
#include <cassert>
#include <cstdio>
#include "radio_policy.h"

int main() {
    using namespace RadioPolicy;
    Inbox work;
    assert(!work.any() && !work.delivery());
    assert(work.post(Inbox::Link));
    assert(!work.post(Inbox::Link));      // already scheduled
    assert(work.any() && !work.delivery());
    assert(!work.post(Inbox::Delivery));  // error or payload before poll
    assert(work.delivery());              // still visible to pollBeforeWave
    assert(!work.post(Inbox::Delivery));  // lock unavailable, retry stays pending
    assert(work.any() && work.delivery());
    work.taken();
    assert(!work.any() && !work.delivery());
    assert(work.post(Inbox::Delivery));
    assert(!work.post(Inbox::Link));      // reverse order must work too
    assert(work.delivery());
    work.taken();
    assert(work.post(Inbox::Link));       // authentication failure / disconnect
    work.taken();
    assert(!work.any());

    Advertising adv;
    adv.checkedAt = 101;
    assert(adv.wait(101, false) == 1000);
    assert(adv.wait(1101, false) == 0);   // failed start still due
    adv.healthy = true;
    assert(adv.wait(101, false) == UINT32_MAX);
    assert(adv.retry(1101) == 0);         // RTC tick can still inspect it
    assert(adv.wait(401, true) == 700);   // mode transition kept
    adv.standby = true;
    assert(adv.wait(401, true) == UINT32_MAX);
    adv.healthy = false;
    adv.checkedAt = UINT32_MAX - 199;
    assert(adv.wait(0, true) == 800);
    assert(adv.wait(800, true) == 0);

    assert(!bulk(1, 2000, 999) && bulk(1, 2000, 1000) && bulk(2, 2000, 999));
    GapReview gap;
    gap.start();
    assert(!gap.check(1000, true, 156));  // negotiated 195 ms
    assert(!gap.check(2000, true, 12));
    assert(!gap.check(6999, true, 12));
    assert(gap.check(7000, true, 12));    // persistent 15 ms
    assert(!gap.check(8000, true, 12));
    std::puts("PASS radio pending coalescing, delivery hint, advertising retry, wrap, bulk and GAP");
}
