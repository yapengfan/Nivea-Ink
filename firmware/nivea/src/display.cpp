#include "display.h"

#include <Arduino.h>
#include <cstdlib>
#include <epd_driver.h>
#include <esp_heap_caps.h>


static_assert(Display::Width == EPD_WIDTH && Display::Height == EPD_HEIGHT,
              "Logical canvas must match the LILYGO landscape driver");
static_assert(EPD_WIDTH % 2 == 0, "LILYGO uses two pixels per framebuffer byte");

namespace {
static_assert(Canvas::FrameBytes == Display::FrameBytes, "Canvas and panel storage must match");
constexpr uint8_t White = 0xff;

struct HeapSnapshot {
    size_t internal;
    size_t spiram;
};

HeapSnapshot logHeap(const char *stage)
{
    const HeapSnapshot free = {
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
    };
    Serial.printf("[DISPLAY] %s: internal_free=%u B, spiram_free=%u B\n",
                  stage, static_cast<unsigned>(free.internal), static_cast<unsigned>(free.spiram));
    return free;
}
}

bool Display::begin()
{
#if defined(ARDUINO_ARCH_ESP32) && defined(LILYGO_T5_EPD47_S3)
    // A software reset may leave the external latch powered. Establish a
    // safe idle state before either framebuffer failure can return.
    epd_supply_init();
#endif
    logHeap("begin");
    if (!psramFound()) {
        Serial.println("[DISPLAY] Framebuffer not allocated: PSRAM unavailable after Arduino startup");
        return false;
    }

    frame_ = static_cast<uint8_t *>(ps_malloc(FrameBytes));
    Serial.printf("[DISPLAY] framebuffer=%s, requested=%u B\n",
                  frame_ ? "allocated" : "failed", static_cast<unsigned>(FrameBytes));
    if (!frame_) {
        logHeap("allocation failure");
        return false;
    }

    clearFrame();
    const auto before = logHeap("before epd_init");
    epd_init();
    const auto after = logHeap("after epd_init");
    Serial.printf("[DISPLAY] epd_init free delta: internal=%+ld B, spiram=%+ld B\n",
                  static_cast<long>(after.internal) - static_cast<long>(before.internal),
                  static_cast<long>(after.spiram) - static_cast<long>(before.spiram));
    if (!epd_pipeline_ready()) {
        Serial.println("[DISPLAY] driver unavailable");
        std::free(frame_);
        frame_ = nullptr;
        return false;
    }
    shadow_ = static_cast<uint8_t *>(ps_malloc(FrameBytes + LocalRefresh::ScratchBytes));
    if (!shadow_)
        Serial.println("[DISPLAY] shadow allocation failed; full refresh only");
    return true;
}

void Display::clearFrame()
{
    memset(frame_, White, FrameBytes);
}

void Display::plan(LocalRefresh::Plan &result, bool samePage, Box dirty) const
{
    LocalRefresh::compare(result, shadowValid_ ? shadow_ : nullptr, frame_,
                          samePage && partials_ < LocalRefresh::MaxPartials,
                          LocalRefresh::MaxAccumulatedPixels - partialArea_, dirty);
}

void Display::commit()
{
    if (shadow_) {
        memcpy(shadow_, frame_, FrameBytes);
        shadowValid_ = true;
    }
}

bool Display::refreshPartial(const LocalRefresh::Plan &plan, RefreshTiming &timing)
{
    timing = {};
    if (!frame_ || !shadowValid_ || !epd_pipeline_ready() || plan.mode != LocalRefresh::Mode::Partial)
        return false;
    // A white (15) nibble is a no-op in both waveforms. Draw only genuine
    // black-to-white or white-to-black transitions within the aligned boxes.
    auto *const sparse = shadow_ + FrameBytes;
    const auto drive = [&](Box box, bool erase) {
        unsigned changed = 0;
        size_t out = 0;
        for (int y = box.y; y < box.y + box.h; ++y) {
            size_t pos = size_t(y) * (Width / 2) + box.x / 2;
            for (int x = 0; x < box.w / 2; ++x, ++pos) {
                const uint8_t before = shadow_[pos], after = frame_[pos];
                const auto active = (before ^ after) & (erase ? after : before);
                const bool lo = (active & 0x0f) == 0x0f, hi = (active & 0xf0) == 0xf0;
                sparse[out++] = uint8_t((lo ? 0 : 0x0f) | (hi ? 0 : 0xf0));
                changed += unsigned(lo) + unsigned(hi);
            }
        }
        if (changed)
            epd_draw_image({box.x, box.y, box.w, box.h}, sparse, erase ? WHITE_ON_WHITE : BLACK_ON_WHITE);
        return changed;
    };
    const auto start = millis();
    timing.started = true;
    shadowValid_ = false;
    epd_poweron();
    for (unsigned i = 0; i < plan.count && epd_pipeline_ready(); ++i) {
        timing.erased += drive(plan.regions[i], true);
        if (epd_pipeline_ready())
            timing.drawn += drive(plan.regions[i], false);
    }
    epd_poweroff();
    timing.totalMs = millis() - start;
    if (!epd_pipeline_ready())
        return false;
    ++partials_;
    partialArea_ += plan.area;
    // Only successful, tile-aligned drives advance the committed shadow.
    for (unsigned i = 0; i < plan.count; ++i) {
        const auto r = plan.regions[i];
        for (int y = r.y; y < r.y + r.h; ++y) {
            const auto offset = (y * Width + r.x) / 2;
            memcpy(shadow_ + offset, frame_ + offset, r.w / 2);
        }
    }
    shadowValid_ = true;
    return true;
}

bool Display::refresh(RefreshTiming *timing)
{
    if (timing)
        *timing = {};
    if (!frame_ || !epd_recover_pipeline())
        return false;
    if (firstRefresh_) {
        logHeap("before first refresh");
    }
    const auto start = timing ? millis() : 0;
    if (timing) timing->started = true;
    shadowValid_ = false;
    epd_poweron();
    const auto clearStart = timing ? millis() : 0;
    // The BLACK_ON_WHITE waveform needs a white panel to replace old text.
    epd_clear();
    const auto grayStart = timing ? millis() : 0;
    epd_draw_grayscale_image(epd_full_screen(), frame_);
    const auto grayEnd = timing ? millis() : 0;
    epd_poweroff();
    if (timing) {
        timing->clearMs = grayStart - clearStart;
        timing->grayMs = grayEnd - grayStart;
        timing->totalMs = millis() - start;
    }
    if (firstRefresh_) {
        firstRefresh_ = false;
        logHeap("after first refresh");
    }
    if (!epd_pipeline_ready())
        return false;
    partials_ = 0;
    partialArea_ = 0;
    commit();
    return true;
}
