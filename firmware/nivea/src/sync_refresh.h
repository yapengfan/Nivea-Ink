#pragma once
#include "receiver.h"
#include "navigation.h"
namespace Sync {
class PageChanges {
  public:
    static constexpr uint32_t QuietMs = 850;
    static constexpr uint32_t MaxWaitMs = 5000;

    void touch(Page page, uint32_t now) {
        const auto flag = bit(page);
        // A released page already owes a presentation of its latest model.
        if (ready & flag)
            return;
        if (!waiting)
            first = now;
        latest = now;
        waiting |= flag;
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
    bool pending(Page page) const { return (waiting | ready) & bit(page); }
    void presented(Page page) {
        waiting &= ~bit(page);
        ready &= ~bit(page);
    }
    uint32_t release(uint32_t now) {
        if (!waiting || (now - latest < QuietMs && now - first < MaxWaitMs))
            return 0;
        const auto pages = waiting;
        ready |= pages;
        waiting = 0;
        return pages;
    }

  private:
    static uint32_t bit(Page page) { return 1u << int(page); }
    uint32_t waiting = 0, ready = 0, first = 0, latest = 0;
};
} // namespace Sync
