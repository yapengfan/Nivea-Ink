#pragma once

#include "canvas.h"
#include "local_refresh.h"
#include <stddef.h>
#include <stdint.h>

class Display {
public:
    static constexpr int Width = 960;
    static constexpr int Height = 540;
    static constexpr size_t FrameBytes = (Width / 2) * Height;

    bool begin();
    void clearFrame();
    Canvas canvas() { return Canvas(frame_); }
    struct RefreshTiming {
        uint32_t clearMs = 0, grayMs = 0, totalMs = 0;
        unsigned erased = 0, drawn = 0;
        bool started = false;
    };
    bool refresh(RefreshTiming *timing = nullptr);
    void plan(LocalRefresh::Plan &result, bool samePage, Box dirty = {0, 0, Width, Height}) const;
    bool refreshPartial(const LocalRefresh::Plan &plan, RefreshTiming &timing);
    bool partialAvailable() const { return shadow_ != nullptr; }
    const uint8_t *pixels() const { return frame_; }

private:
    bool firstRefresh_ = true;
    bool shadowValid_ = false;
    unsigned partials_ = 0;
    int partialArea_ = 0;
    uint8_t *frame_ = nullptr;
    uint8_t *shadow_ = nullptr;
    void commit();
};
