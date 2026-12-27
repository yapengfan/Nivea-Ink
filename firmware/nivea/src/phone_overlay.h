#pragma once
#include "receiver.h"
#include <utility>

namespace Sync {
// Main-loop ownership only. A mobile session has its own timestamp watermark.
// A failed first packet must leave the desktop entry and all Text views intact.
class PhoneOverlay {
    Entry saved;
    bool active_ = false;
  public:
    bool active() const { return active_; }

    const char *put(Receiver &r, Slot slot, const char *body, size_t size, int64_t now,
                    bool &changed, std::unique_ptr<Doc> doc) {
        if (slot != GitHub && slot != Calendar) return "SOURCE";
        auto &entry = r.entries[slot];
        if (!active_) std::swap(saved, entry);
        const auto *result = r.accept(body, size, slot, Origin::Phone, now, true, false,
                                      &changed, std::move(doc));
        if (!active_) {
            if (entry.packet) active_ = true;
            else std::swap(saved, entry);
        }
        return result;
    }

    bool restore(Entry &entry) {
        if (!active_) return false;
        entry = std::move(saved);
        saved = Entry{};
        entry.online = false;
        active_ = false;
        return true;
    }
};
} // namespace Sync
