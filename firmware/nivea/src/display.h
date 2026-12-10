#pragma once

#include "canvas.h"
#include "quota_mono.h"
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
        bool started = false;
    };
    bool refresh(RefreshTiming *timing = nullptr);
    bool refreshQuota(const QuotaMono::Delta &delta, uint32_t &elapsedMs,
                      const QuotaMono::Delta *stamp = nullptr);
    const uint8_t *pixels() const { return frame_; }

private:
    bool firstRefresh_ = true;
    uint8_t *frame_ = nullptr;
};
