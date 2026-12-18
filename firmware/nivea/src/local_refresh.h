#pragma once

#include "canvas.h"
#include <algorithm>

namespace LocalRefresh {
enum class Mode { Unchanged, Partial, Full };
constexpr int TileWidth = 16, TileHeight = 8;
constexpr unsigned MaxRegions = 6, MaxPartials = 8;
constexpr int MaxRegionPixels = 32768;
constexpr int MaxPartialPixels = Canvas::Width * Canvas::Height / 10;
constexpr int MaxAccumulatedPixels = Canvas::Width * Canvas::Height / 2;
constexpr size_t ScratchBytes = MaxRegionPixels / 2;
static_assert(Canvas::Width % TileWidth == 0 && Canvas::Width / TileWidth <= 64);

struct Plan {
    Mode mode = Mode::Full;
    unsigned count = 0;
    int area = 0;
    Box regions[MaxRegions]{};
};

inline void monochrome(Canvas &canvas, Box box) {
    box = intersect(box, canvas.clip);
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x)
            canvas.pixel(x, y, canvas.sample(x, y) < 8 ? 0 : 15);
}

inline bool addRegion(Plan &plan, Box box) {
    for (unsigned i = 0; i < plan.count;) {
        const auto r = plan.regions[i];
        const int x = std::min(box.x, r.x), y = std::min(box.y, r.y);
        const Box combined{x, y, std::max(box.x + box.w, r.x + r.w) - x,
                           std::max(box.y + box.h, r.y + r.h) - y};
        const int gapX = combined.w - box.w - r.w;
        const int gapY = combined.h - box.h - r.h;
        const bool overlap = gapX < 0 && gapY < 0;
        const bool nearby = gapX <= TileWidth && gapY <= TileHeight &&
            combined.w * combined.h <= box.w * box.h + r.w * r.h + 4 * TileWidth * TileHeight;
        if (!overlap && !nearby) {
            ++i;
            continue;
        }
        box = combined;
        plan.regions[i] = plan.regions[--plan.count];
        i = 0;
    }
    if (plan.count == MaxRegions || box.w * box.h > MaxRegionPixels)
        return false;
    plan.regions[plan.count++] = box;
    return true;
}

inline void compare(Plan &plan, const uint8_t *shown, const uint8_t *target,
                    bool partialAllowed, int remainingArea,
                    Box dirty = {0, 0, Canvas::Width, Canvas::Height}) {
    plan.mode = Mode::Full;
    plan.count = 0;
    plan.area = 0;
    if (!shown)
        return;
    // Only the presenter may narrow this bound, for isolated redraws.
    const int first = dirty.x / 2, last = (dirty.x + dirty.w + 1) / 2;
    const int bottom = dirty.y + dirty.h;
    constexpr int columns = Canvas::Width / TileWidth;
    for (int top = dirty.y / TileHeight * TileHeight; top < bottom; top += TileHeight) {
        uint64_t tiles = 0;
        const int rows = std::min(TileHeight, Canvas::Height - top);
        for (int y = std::max(top, dirty.y); y < std::min(bottom, top + rows); ++y) {
            const size_t start = size_t(y) * (Canvas::Width / 2);
            if (!memcmp(shown + start + first, target + start + first, last - first))
                continue;
            if (!partialAllowed)
                return;
            for (int i = first; i < last; ++i) {
                const auto before = shown[start + i], after = target[start + i];
                const auto delta = before ^ after;
                if (!delta)
                    continue;
                // A changed nibble must be exactly black <-> white. Gray
                // neighbors can share the same packed byte without being driven.
                if ((delta & 0x0f) && ((delta & 0x0f) != 0x0f || ((before & 0x0f) && (after & 0x0f))))
                    return;
                if ((delta & 0xf0) && ((delta & 0xf0) != 0xf0 || ((before & 0xf0) && (after & 0xf0))))
                    return;
                tiles |= UINT64_C(1) << (i / (TileWidth / 2));
            }
        }
        for (int left = 0; left < columns;) {
            if (!(tiles & (UINT64_C(1) << left))) {
                ++left;
                continue;
            }
            int right = left + 1;
            while (right < columns && (tiles & (UINT64_C(1) << right)))
                ++right;
            if (!addRegion(plan, {left * TileWidth, top, (right - left) * TileWidth, rows}))
                return;
            left = right;
        }
    }
    for (unsigned i = 0; i < plan.count; ++i)
        plan.area += plan.regions[i].w * plan.regions[i].h;
    if (!plan.count) plan.mode = Mode::Unchanged;
    else if (plan.area <= remainingArea && plan.area <= MaxPartialPixels)
        plan.mode = Mode::Partial;
}
} // namespace LocalRefresh
