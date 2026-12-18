#pragma once

#include "navigation.h"

// During a physical refresh the input task owns this copy, not the UI. One
// completed gesture per visible revision prevents replay into an unseen page.
class TouchCapture {
    GestureReader reader;
    Gesture first{};
    uint32_t releasedAt = 0;
  public:
    void begin(const GestureReader &active) {
        reader = active;
        first = {};
    }
    void sample(uint8_t count, int x, int y, uint32_t when) {
        auto g = reader.sample(count, x, y, when);
        if (g.kind != GestureKind::None && !pending()) {
            first = g;
            releasedAt = when;
        }
    }
    void finish(GestureReader &active, bool sameView, bool safeTap) {
        if (pending() || !sameView || !safeTap) reader.cancel();
        active = reader;
        if (!sameView || (!safeTap && first.kind == GestureKind::Tap)) first = {};
    }
    bool pending() const { return first.kind != GestureKind::None; }
    bool take(uint32_t now, Gesture &result) {
        if (!pending()) return false;
        result = first;
        first = {};
        // Do not apply delayed controls after an abnormally slow refresh.
        return now - releasedAt <= 2500;
    }
};
