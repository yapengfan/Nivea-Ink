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
    enum Action { None, Section, Shutdown };
    void reset(bool down, uint32_t now) {
        raw = stable = down;
        blocked = true;
        edge = now;
    }
    uint32_t nextWaitMs(uint32_t now) const {
        if (blocked) return raw ? UINT32_MAX : Deadline::after(now, edge, 35);
        if (raw != stable) return Deadline::after(now, edge, 35);
        if (!stable) return UINT32_MAX;
        return Deadline::both(Deadline::after(now, edge, 35), Deadline::after(now, start, 2000));
    }
    Action update(bool down, uint32_t now) {
        if (raw != down) {
            raw = down;
            edge = now;
        }
        if (now - edge < 35) return None;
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
