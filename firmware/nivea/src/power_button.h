#pragma once
#include <stdint.h>
#include "deadline.h"

class ReleaseGuard {
    uint32_t released;
  public:
    explicit ReleaseGuard(uint32_t now) : released(now) {}
    bool ready(bool down, uint32_t now) {
        if (down) released = now;
        return !down && now - released >= 80;
    }
};

class PowerButton {
    bool raw = false, stable = false, blocked = true;
    uint32_t edge = 0, start = 0;
  public:
    static constexpr uint32_t DebounceMs = 35;
    enum Action { None, Section, Shutdown };
    void reset(bool down, uint32_t now) {
        raw = stable = down;
        blocked = true;
        edge = now;
    }
    uint32_t nextWaitMs(uint32_t now) const {
        if (blocked) return raw ? UINT32_MAX : Deadline::after(now, edge, DebounceMs);
        if (raw != stable) return Deadline::after(now, edge, DebounceMs);
        if (!stable) return UINT32_MAX;
        return Deadline::both(Deadline::after(now, edge, DebounceMs), Deadline::after(now, start, 2000));
    }
    // Settle the preceding level only up to the first edge. The final
    // level must then remain stable for a fresh debounce period.
    Action replay(uint32_t first, uint32_t last, bool down, bool toggled) {
        const Action action = update(raw, first);
        if (raw != down || toggled) {
            raw = down;
            edge = last;
        }
        return action;
    }
    Action update(bool down, uint32_t now) {
        if (raw != down) {
            raw = down;
            edge = now;
        }
        if (now - edge < DebounceMs) return None;
        if (blocked) {
            if (!down) blocked = stable = false;
            return None;
        }
        if (stable != down) {
            stable = down;
            if (!down) return edge - start >= 2000 ? Shutdown : Section;
            start = edge;
        }
        if (stable && now - start >= 2000) {
            blocked = true;
            return Shutdown;
        }
        return None;
    }
};

// Single GPIO, not a FIFO of interrupt invocations. Caller serializes access
// between the ISR and the loop. Only consecutive unsettled edges can merge.
class ButtonEdges {
  public:
    struct Burst { uint32_t first, last; bool down, toggled; };
    static constexpr unsigned Capacity = 16;
    bool pending() const { return count != 0; }
    bool overflowed() const { return lost; }
    void clear() { head = count = 0; lost = false; }

    // Called from an IRAM ISR. No scheduler, allocation or GPIO calls here.
    inline bool push(uint32_t now, bool down) {
        if (count) {
            auto &tail = data[(head + count - 1) % Capacity];
            if (tail.down == down) return true;
            if (now - tail.last < PowerButton::DebounceMs) {
                tail.last = now;
                tail.down = down;
                tail.toggled = true;
                return true;
            }
        }
        if (count == Capacity) {
            lost = true;
            return false;
        }
        data[(head + count) % Capacity] = {now, now, down, false};
        ++count;
        return true;
    }
    bool pop(Burst &burst) {
        if (!count) return false;
        burst = data[head];
        head = (head + 1) % Capacity;
        --count;
        return true;
    }
  private:
    Burst data[Capacity]{};
    unsigned head = 0, count = 0;
    bool lost = false;
};
