#pragma once

#include "canvas.h"
#include <array>

namespace QuotaMono {
// resetPanel's RESETS IN text is clipped to (806,435,122,32).
// The window extends left to a byte boundary for the 1-bit driver.
constexpr Box Window{800, 435, 128, 32};
static_assert(Window.x % 8 == 0 && Window.w % 8 == 0, "Driver needs byte alignment");
constexpr size_t Stride = Window.w / 8;
using Mask = std::array<uint8_t, Stride * Window.h>;

inline Mask rasterize(Canvas canvas) {
    Mask black{};
    for (int row = 0; row < Window.h; ++row) {
        for (int col = 0; col < Window.w; ++col) {
            const int x = Window.x + col, y = Window.y + row;
            const bool ink = canvas.sample(x, y) < 8;
            canvas.pixel(x, y, ink ? 0 : 15);
            if (ink)
                black[row * Stride + col / 8] |= uint8_t(1u << (col % 8));
        }
    }
    return black;
}

struct Delta {
    Mask erase{}, ink{};
    unsigned removed = 0, added = 0;
};

inline Delta difference(const Mask &visible, const Mask &next) {
    Delta delta;
    for (size_t i = 0; i < visible.size(); ++i) {
        const auto erase = uint8_t(visible[i] & ~next[i]);
        const auto ink = uint8_t(next[i] & ~visible[i]);
        delta.erase[i] = erase;
        delta.ink[i] = ink;
        for (unsigned bit = 1; bit <= 0x80; bit <<= 1) {
            delta.removed += (erase & bit) != 0;
            delta.added += (ink & bit) != 0;
        }
    }
    return delta;
}
} // namespace QuotaMono
