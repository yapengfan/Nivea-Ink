#pragma once
#include "receiver.h"
#include "navigation.h"
namespace Sync {
class PageChanges {
  public:
    static constexpr uint32_t QuietMs = 850;
    static constexpr uint32_t MaxWaitMs = 5000;

    void touch(Page page, uint32_t now) {
        if (!dirty)
            first = now;
        latest = now;
        dirty |= 1u << int(page);
    }
    void touch(Slot s, uint32_t now) {
        if (s <= PhoneMusic)
            touch(Page::Overview, now);
        if (s == Feed)
            touch(Page::Feed, now);
        if (s == ComputerMusic || s == PhoneMusic)
            touch(Page::Music, now);
        if (s == PhoneMusic)
            touch(Page::Connections, now);
        if (s == GitHub)
            touch(Page::GitHub, now);
        if (s == News)
            touch(Page::News, now);
        if (s == Weather || s == Calendar)
            touch(Page::Today, now);
    }
    void discard(Page page) { dirty &= ~(1u << int(page)); }
    uint32_t take(uint32_t now) {
        if (!dirty || (now - latest < QuietMs && now - first < MaxWaitMs))
            return 0;
        uint32_t pages = dirty;
        dirty = 0;
        return pages;
    }

  private:
    uint32_t dirty = 0, first = 0, latest = 0;
};
} // namespace Sync
