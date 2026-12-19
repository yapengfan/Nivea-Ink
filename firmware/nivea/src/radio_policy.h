#pragma once
#include <atomic>
#include <stdint.h>
#include "deadline.h"

namespace RadioPolicy {
// The callback sets these hints and loopTask clears them under the same
// mailbox mutex. The unlocked fast path never reads the mailbox itself.
struct Inbox {
    enum Kind : uint32_t { Link = 1, Delivery = 2 };
    std::atomic<uint32_t> flags{0};
    bool post(Kind kind) {
        return flags.fetch_or(kind, std::memory_order_release) == 0;
    }
    bool any() const { return flags.load(std::memory_order_acquire) != 0; }
    bool delivery() const { return (flags.load(std::memory_order_acquire) & Delivery) != 0; }
    void taken() { flags.store(0, std::memory_order_release); }
};

// Healthy advertising is inspected on the existing 1 s RTC poll. A failed
// start/stop or pending profile change must still get its own retry deadline.
struct Advertising {
    static constexpr uint32_t RetryMs = 1000;
    uint32_t checkedAt = 0;
    bool healthy = false;
    bool standby = false;
    uint32_t retry(uint32_t now) const { return Deadline::after(now, checkedAt, RetryMs); }
    uint32_t wait(uint32_t now, bool lowPower) const {
        return healthy && standby == lowPower ? UINT32_MAX : retry(now);
    }
};

inline bool bulk(uint16_t total, uint32_t tick, uint32_t previous) {
    return total > 1 || tick - previous <= 1000;
}

// Windows can finish a previous fast request after we have returned to
// idle. Confirm a persistent mismatch twice before a single retry. This
// observer only uses already scheduled polls and never disconnects a peer.
struct GapReview {
    uint32_t firstFast = 0, lastRetry = 0;
    bool suspect = false, tried = false, limited = false;
    void start() { suspect = tried = false; }
    bool due(uint32_t now) const { return suspect && now - firstFast >= 5000; }
    bool check(uint32_t now, bool idle, uint16_t interval) {
        if (!idle || !interval || interval >= 80 || tried) {
            suspect = false;
            return false;
        }
        if (!suspect) {
            suspect = true;
            firstFast = now;
            return false;
        }
        if (!due(now)) return false;
        suspect = false;
        tried = true;
        if (limited && now - lastRetry < 60000) return false;
        lastRetry = now;
        limited = true;
        return true;
    }
};
}
