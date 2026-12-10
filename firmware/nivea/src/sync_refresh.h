#pragma once
#include "receiver.h"
#include "navigation.h"
namespace Sync {
class PageChanges {
  public:
    void touch(Slot s) {
        if (s == Quota)
            pendingQuota = true;
        if (s <= PhoneMusic)
            mark(Page::Overview);
        if (s == Feed)
            mark(Page::Feed);
        if (s == ComputerMusic || s == PhoneMusic)
            mark(Page::Music);
        if (s == PhoneMusic)
            mark(Page::Connections);
        if (s == GitHub)
            mark(Page::GitHub);
        if (s == News)
            mark(Page::News);
        if (s == Weather || s == Calendar)
            mark(Page::Today);
    }
    bool quotaPending() const { return pendingQuota; }
    uint32_t take(uint32_t now) {
        if (!dirty || now - lastUpdate < 5000)
            return 0;
        uint32_t pages = dirty;
        dirty = 0;
        pendingQuota = false;
        lastUpdate = now;
        return pages;
    }

  private:
    void mark(Page page) { dirty |= 1u << int(page); }
    uint32_t dirty = 0, lastUpdate = 0;
    bool pendingQuota = false;
};
} // namespace Sync
