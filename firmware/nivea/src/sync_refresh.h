#pragma once
#include "receiver.h"
#include "navigation.h"
namespace Sync {
class PageChanges {
  public:
    static constexpr uint32_t QuietMs = 850;
    static constexpr uint32_t MaxWaitMs = 5000;

    void touchUpcoming(int64_t before, int64_t after, uint32_t now) {
        if (before != after) touch(Calendar, now);
    }
    void touchReset(uint32_t now) {
        const bool isolated = !pending(Page::Overview) || resetOnly_;
        touch(Page::Overview, now);
        resetOnly_ = isolated;
    }
    bool resetOnly() const { return resetOnly_ && pending(Page::Overview); }
    void touch(Page page, uint32_t now) {
        if (page == Page::Overview) resetOnly_ = false;
        const auto flag = bit(page);
        // A released page already owes a presentation of its latest model.
        if (ready & flag)
            return;
        if (!waiting)
            first = now;
        latest = now;
        waiting |= flag;
    }
    void touch(Slot s, uint32_t now, bool musicHeartbeat = false) {
        if (musicHeartbeat && (s == ComputerMusic || s == PhoneMusic)) {
            // Only Music shows the timestamp. Quality and source changes use
            // the normal fan-out, as do changes to the playback payload.
            touch(Page::Music, now);
            return;
        }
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
    // Released pages can be off screen indefinitely; only waiting has a deadline.
    uint32_t nextWaitMs(uint32_t now) const {
        return waiting ? Deadline::sooner(Deadline::after(now, latest, QuietMs),
                                           Deadline::after(now, first, MaxWaitMs)) : UINT32_MAX;
    }
    // Hidden revisions remain pending. Navigation presents the latest model
    // immediately and release() still runs on every regular loop iteration.
    uint32_t visibleWaitMs(uint32_t now, Page visible) const {
        return waiting & bit(visible) ? nextWaitMs(now) : UINT32_MAX;
    }
    uint32_t release(uint32_t now) {
        if (nextWaitMs(now) != 0)
            return 0;
        const auto pages = waiting;
        ready |= pages;
        waiting = 0;
        return pages;
    }

  private:
    static uint32_t bit(Page page) { return 1u << int(page); }
    bool resetOnly_ = false;
    uint32_t waiting = 0, ready = 0, first = 0, latest = 0;
};
} // namespace Sync
