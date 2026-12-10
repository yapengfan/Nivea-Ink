#pragma once

#include "canvas.h"
#include <array>

namespace QuotaMono {
// resetPanel's RESETS IN text is clipped to (806,435,122,32).
// The window extends left to a byte boundary for the 1-bit driver.
constexpr Box Window{800, 435, 128, 32};
constexpr Box StampWindow{96, 341, 144, 20};
static_assert(Window.x % 8 == 0 && Window.w % 8 == 0, "Driver needs byte alignment");
static_assert(StampWindow.x % 8 == 0 && StampWindow.w % 8 == 0, "Driver needs byte alignment");
constexpr size_t Stride = Window.w / 8;
using Mask = std::array<uint8_t, Stride * Window.h>;
static_assert(StampWindow.w * StampWindow.h / 8 <= Mask{}.size(), "Stamp fits the same mask storage");

inline void rasterize(Canvas canvas, Box box, Mask &black) {
    black.fill(0);
    for (int row = 0; row < box.h; ++row) {
        for (int col = 0; col < box.w; ++col) {
            const int x = box.x + col, y = box.y + row;
            const bool ink = canvas.sample(x, y) < 8;
            canvas.pixel(x, y, ink ? 0 : 15);
            if (ink)
                black[row * (box.w / 8) + col / 8] |= uint8_t(1u << (col % 8));
        }
    }
}

struct Delta {
    Mask erase{}, ink{};
    unsigned removed = 0, added = 0;
};

inline void difference(const Mask &visible, const Mask &next, Delta &delta) {
    delta.removed = 0;
    delta.added = 0;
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
}
} // namespace QuotaMono
