#pragma once
#include <stdint.h>

namespace RadioPolicy {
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
