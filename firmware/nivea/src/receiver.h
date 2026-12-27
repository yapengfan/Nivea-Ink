#include "clock_format.h"
#pragma once
#include <rapidjson/document.h>
#include <cstdint>
#include <memory>
#include <string>

namespace Sync {
struct Allocator {
    static const bool kNeedFree = true;
    void *Malloc(size_t n);
    void *Realloc(void *p, size_t oldSize, size_t n);
    static void Free(void *p);
};
// Small snapshots should not retain RapidJSON's 64 KiB default chunk each.
// Variable-size documents grow on demand, still in the same PSRAM allocator.
struct Pool : rapidjson::MemoryPoolAllocator<Allocator> {
    explicit Pool(size_t size = 4096) : rapidjson::MemoryPoolAllocator<Allocator>(size) {}
};
using Doc = rapidjson::GenericDocument<rapidjson::UTF8<>, Pool, Allocator>;
using V = Doc::ValueType;
enum Slot {
    Quota,
    Usage,
    Feed,
    ComputerMusic,
    PhoneMusic,
    Weather,
    Calendar,
    Indoor,
    Device,
    GitHub,
    News,
    Count
};
extern const char *const types[Count];
constexpr size_t GitHubMaxBytes = 16384;
constexpr size_t NewsMaxBytes = 32768;
enum class NewsState { Waiting, Unconfigured, Pending, Ready, Empty, Partial, Failed, ConfigError };
enum class NewsFault { None, Network, Bridge, Unsupported, Invalid };
inline NewsFault newsHttpFault(int status, bool wifi) {
    if (!wifi) return NewsFault::Network;
    if (status == 404) return NewsFault::Unsupported;
    if (status == -2) return NewsFault::Invalid;
    return NewsFault::Bridge;
}
inline bool bridgeSlot(Slot slot) { return slot <= Calendar || slot == GitHub || slot == News; }
enum class Origin { Bridge, Local, Cache, Phone };
enum class Quality { Empty, Live, Cached, Stale };
const char *label(Quality);

struct CalendarSnapshot;
bool calendarSnapshotValue(const V &, CalendarSnapshot &);
bool parseDocument(const char *, size_t, Doc &);
const char *validate(const char *, size_t, Doc &, Slot &);
struct Entry {
    std::unique_ptr<Doc> packet;
    int64_t at = UnknownTime, contentAt = UnknownTime;
    bool online = false;
    bool sourceStale = false;
    bool provisionalTime = false;
};
class Receiver {
  public:
    Entry entries[Count];
    NewsState newsState = NewsState::Waiting;
    NewsFault newsFault = NewsFault::None;
    void setNewsFault(NewsFault fault) {
        newsFault = fault;
        if (fault != NewsFault::None)
            entries[News].online = false;
    }
    void configure(std::string provider, std::string place, std::string calendar, bool follow = false);
    bool selected(Slot s) const {
        return s == Weather    ? !weatherProvider.empty() && (followWeather || !weatherPlace.empty())
               : s == Calendar ? !calendarSource.empty()
                               : true;
    }
    const char *accept(const char *, size_t, Slot expected, Origin, int64_t now, bool online,
                       bool sourceStale = false, bool *contentChanged = nullptr,
                       std::unique_ptr<Doc> parsed = nullptr,
                       void (*bindWeather)(const V &) = nullptr, bool *musicHeartbeat = nullptr);
    Quality quality(Slot, int64_t now) const;
    Slot music(int64_t now) const;
    bool currentDay(Slot, int64_t now) const;

  private:
    const char *acceptNews(std::unique_ptr<Doc>, Origin, int64_t, bool, bool *);
    int64_t newsObservation = UnknownTime;
    bool followWeather = false;
    std::string weatherProvider, weatherPlace, calendarSource;
};
} // namespace Sync
