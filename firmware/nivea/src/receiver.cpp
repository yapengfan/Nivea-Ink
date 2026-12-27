#include "receiver.h"
#include "calendar_snapshot.h"
#include "weather_config.h"
#include "clock_format.h"
#include <cmath>
#include <rapidjson/memorystream.h>
#include <cstring>
#include <cstdlib>
#include <new>
#ifdef ESP32
#include <esp_heap_caps.h>
#endif
namespace Sync {
void *Allocator::Malloc(size_t n) { return Realloc(nullptr, 0, n); }
void *Allocator::Realloc(void *p, size_t, size_t n) {
    if (!n) {
        Free(p);
        return nullptr;
    }
#ifdef ESP32
    void *result = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void *result = std::realloc(p, n);
#endif
    if (!result)
        throw std::bad_alloc();
    return result;
}
void Allocator::Free(void *p) { std::free(p); }
const char *const types[Count] = {"codex.quota",    "codex.usage",        "codex.feed",
                                  "music.current",  "music.current",      "weather.current",
                                  "calendar.today", "environment.indoor", "device.status",
                                  "github.repositories", "news.rss"};
namespace {
bool framedJson(const char *raw, size_t n) {
    if (memchr(raw, 0, n))
        return false;

    // Bound recursive validation; legal V1 envelopes are at most six containers deep.
    unsigned depth = 0;
    bool quoted = false, escape = false;
    for (size_t i = 0; i < n; ++i) {
        char c = raw[i];
        if (quoted) {
            if (escape)
                escape = false;
            else if (c == '\\')
                escape = true;
            else if (c == '"')
                quoted = false;
        } else if (c == '"')
            quoted = true;
        else if (c == '{' || c == '[') {
            if (++depth > 12)
                return false;
        } else if (c == '}' || c == ']')
            --depth;
    }
    return true;
}
bool validDay(const V &v) {
    return v.IsString() && v.GetStringLength() == 10 && civil(v.GetString()) != UnknownTime;
}
bool validStamp(const V &v) {
    return v.IsString() && v.GetStringLength() == strlen(v.GetString()) &&
           timestampMs(v.GetString()) != UnknownTime;
}
bool validString(const V &v, int lo, int hi) {
    if (!v.IsString())
        return false;
    int count = 0;
    bool visible = false;
    rapidjson::MemoryStream stream(v.GetString(), v.GetStringLength());
    while (stream.Tell() < v.GetStringLength()) {
        unsigned cp;
        if (!rapidjson::UTF8<>::Decode(stream, &cp) || (cp >= 0xd800 && cp <= 0xdfff))
            return false;
        ++count;
        bool space = (cp >= 9 && cp <= 13) || (cp >= 28 && cp <= 32) || cp == 0x85 || cp == 0xa0 ||
                     cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200a) || cp == 0x2028 ||
                     cp == 0x2029 || cp == 0x202f || cp == 0x205f || cp == 0x3000;
        visible |= !space;
    }
    return visible && count >= lo && count <= hi;
}
bool number(const V &v, double low, double high, bool integer) {
    if (!v.IsNumber())
        return false;
    double x = v.GetDouble();
    return x >= low && x <= high && (!integer || std::floor(x) == x);
}
bool array(const V &v, unsigned lo, unsigned hi, bool (*check)(const V &)) {
    if (!v.IsArray() || v.Size() < lo || v.Size() > hi)
        return false;
    for (const auto &item : v.GetArray())
        if (!check(item))
            return false;
    return true;
}
#include "schema_v1.inc"
bool unique(const V &v) {
    if (v.IsObject()) {
        if (v.MemberCount() > 32)
            return false;
        for (auto i = v.MemberBegin(); i != v.MemberEnd(); ++i) {
            if (v.FindMember(i->name) != i || !unique(i->value))
                return false;
        }
    } else if (v.IsArray())
        for (auto &item : v.GetArray())
            if (!unique(item))
                return false;
    return true;
}
int offset(const V &d) {
    const auto &z = d["timezone"];
    if (z == "UTC" || z == "Etc/UTC")
        return 0;
    if (z == "Asia/Shanghai")
        return 8;
    return -100;
}
int64_t localDay(int64_t ms, int hours) {
    ms += hours * 3600000LL;
    return ms / Day - (ms % Day < 0);
}
bool repeated(const V &a) {
    for (unsigned i = 0; i < a.Size(); ++i)
        for (unsigned j = 0; j < i; ++j)
            if (a[i]["id"] == a[j]["id"])
                return true;
    return false;
}
bool exceeds(const V &d, const char *a, const char *b) {
    return d.HasMember(a) && d.HasMember(b) && d[a].IsNumber() && d[b].IsNumber() &&
           d[a].GetDouble() > d[b].GetDouble();
}
const char *business(const Doc &p, Slot s, int64_t at) {
    const V &d = p["data"];
    if (s == Usage || s == Calendar) {
        int zone = offset(d);
        if (zone == -100 || (zone == 8 && at < 694224000000LL))
            return "TIMEZONE";
        auto day = localDay(at, zone);
        if (s == Usage) {
            auto &rows = d["dailyLast7Days"];
            int64_t sum = 0;
            for (unsigned i = 0; i < 7; ++i) {
                if (civil(rows[i]["date"].GetString()) != day - 7 + i)
                    return "USAGE_DATES";
                sum += int64_t(rows[i]["tokens"].GetDouble());
            }
            if (d["yesterday"] != rows[6]["tokens"] || d["last7Days"].GetDouble() != sum ||
                int64_t(d["accountTotal"].GetDouble()) <
                    sum + (d["today"].IsNull() ? 0 : int64_t(d["today"].GetDouble())))
                return "USAGE_TOTAL";
        } else {
            if (civil(d["date"].GetString()) != day)
                return "CALENDAR_DAY";
            auto &rows = d["events"];
            if (repeated(rows))
                return "CALENDAR_IDS";
            for (auto &r : rows.GetArray()) {
                bool full = r["allDay"].GetBool();
                auto a = full ? civil(r["startDate"].GetString())
                              : timestampMs(r["startAt"].GetString());
                auto b =
                    full ? civil(r["endDate"].GetString()) : timestampMs(r["endAt"].GetString());
                auto lo = full ? day : day * Day - zone * 3600000LL, hi = lo + (full ? 1 : Day);
                if (a >= b)
                    return "CALENDAR_INTERVAL";
                if (a >= hi || b <= lo)
                    return "CALENDAR_DAY";
            }
        }
    } else if (s == Feed) {
        auto &rows = d["messages"];
        if (repeated(rows))
            return "FEED_IDS";
        int64_t previous = INT64_MAX;
        for (auto &r : rows.GetArray()) {
            auto t = timestampMs(r["occurredAt"].GetString());
            if (t > previous)
                return "FEED_ORDER";
            previous = t;
        }
        if (rows.Size() && timestampMs(rows[0]["occurredAt"].GetString()) > at)
            return "FEED_TIME";
    } else if (s == GitHub) {
        const auto &rows = d["repositories"];
        if (repeated(rows))
            return "GITHUB_IDS";
        const bool blank = rows.Empty() && d["owned"].IsNull() && d["stars"].IsNull() &&
                           d["forks"].IsNull() && !d["partial"].GetBool();
        if (((d["state"] == "unconfigured" || d["state"] == "auth_failed") && !blank) ||
            (d["account"].IsNull() && (!blank || d["state"] == "ready")) ||
            (d["owned"].IsNumber() && d["owned"].GetDouble() < rows.Size()))
            return "GITHUB_STATE";
    } else if ((s == ComputerMusic || s == PhoneMusic) && d["track"].IsObject() &&
               exceeds(d["track"], "positionMs", "durationMs"))
        return "MUSIC_POSITION";
    else if (s == Weather) {
        if (exceeds(d, "todayLowC", "todayHighC"))
            return "WEATHER_RANGE";
        if (p["location"].HasMember("latitude") != p["location"].HasMember("longitude"))
            return "WEATHER_LOCATION";
        if (p.HasMember("forecast")) {
            const auto &forecast = p["forecast"];
            auto date = civil(forecast["localDate"].GetString());
            for (const auto &day : forecast["days"].GetArray()) {
                if (civil(day["date"].GetString()) != ++date)
                    return "WEATHER_DATE";
                if (exceeds(day, "lowC", "highC"))
                    return "WEATHER_RANGE";
            }
        }
    } else if (s == Device && exceeds(d, "storageFreeBytes", "storageTotalBytes"))
        return "DEVICE_STORAGE";
    return "OK";
}
} // namespace
bool readCalendarSnapshot(char *body, size_t size, CalendarSnapshot &result) {
    if (!body || !size || size > CalendarSnapshotMaxBytes || memchr(body, 0, size))
        return false;
    try {
        Doc document;
        body[size] = 0; // The HTTP allocator supplies one extra byte.
        document.ParseInsitu<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(body);
        return !document.HasParseError() && calendarSnapshotValue(document, result);
    } catch (const std::bad_alloc &) {
        return false;
    }
}
bool calendarSnapshotValue(const V &document, CalendarSnapshot &result) {
    if (!document.IsObject() ||
        !document.HasMember("mode") || document["mode"] != "live" ||
        !document.HasMember("modules") || !document["modules"].IsObject() ||
        !document["modules"].HasMember("calendar.today"))
        return false;
    const auto &module = document["modules"]["calendar.today"];
    if (!module.IsObject() || !module.HasMember("status") || !module.HasMember("snapshot"))
        return false;
    const auto &status = module["status"];
    const auto &packet = module["snapshot"];
    CalendarSnapshot next;
    if (document.HasMember("errors") && document["errors"].IsObject() &&
        document["errors"].HasMember("calendar.today")) {
        const auto &reason = document["errors"]["calendar.today"];
        if (status == "no_data" && reason == "Calendar not configured")
            next.reason = CalendarReason::Unconfigured;
        else if (reason == "Calendar file unreadable or invalid" || reason == "Calendar configuration unreadable")
            next.reason = CalendarReason::ReadError;
    }
    if ((status == "live" || status == "cached") && packet.IsObject() &&
        packet.HasMember("source") && packet["source"] == "computer" &&
        packet.HasMember("updatedAt") && validStamp(packet["updatedAt"])) {
        next.at = timestampMs(packet["updatedAt"].GetString());
        if (document.HasMember("calendarNext")) {
            const auto &event = document["calendarNext"];
            if (!event.IsNull()) {
                if (!calendarEvent(event) || event["allDay"].GetBool())
                    return false;
                next.nextStart = timestampMs(event["startAt"].GetString());
                if (timestampMs(event["endAt"].GetString()) <= next.nextStart)
                    return false;
                const auto &title = event["title"];
                next.titleSize = title.GetStringLength();
                memcpy(next.title, title.GetString(), next.titleSize);
            }
        }
    }
    result = next;
    return true;
}
bool parseDocument(const char *raw, size_t n, Doc &p) {
    if (!raw || !n || n > 65536 || !framedJson(raw, n)) return false;
    p.Parse<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(raw, n);
    return !p.HasParseError();
}
// This is a BLE-only phone message. No V1 producer can claim a computer
// packet originated on the phone. Reuse the V1 repository row validator.
static bool phoneRepositories(const V &p) {
    if (p.MemberCount() != 5 || !p.HasMember("source") || p["source"] != "phone" ||
        !p.HasMember("updatedAt") || !validStamp(p["updatedAt"]) ||
        !p.HasMember("data") || !p["data"].IsObject()) return false;
    const auto &d = p["data"];
    if (d.MemberCount() != 7 || !d.HasMember("state") || d["state"] != "ready" ||
        !d.HasMember("account") || !validString(d["account"], 1, 39) ||
        !d.HasMember("partial") || !d["partial"].IsBool() ||
        !d.HasMember("repositories") || !array(d["repositories"], 0, 8, githubRepo)) return false;
    for (const auto *key : {"owned", "stars", "forks"})
        if (!d.HasMember(key) || !(number(d[key], 0, 9007199254740991., true) ||
                                  (d["partial"].GetBool() && d[key].IsNull())))
            return false;
    return true;
}
static const char *validateValue(size_t n, Doc &p, Slot &s, bool phone = false) {
    if (!unique(p))
        return "JSON";
    if (!p.IsObject())
        return "SCHEMA";
    if (!p.HasMember("schemaVersion") || !p["schemaVersion"].IsNumber() ||
        p["schemaVersion"].GetDouble() != 1)
        return "VERSION";
    if (phone && p.HasMember("type") && p["type"] == "nivea.phone.github") {
        s = GitHub;
        if (n > GitHubMaxBytes) return "SIZE";
        if (!phoneRepositories(p)) return "SCHEMA";
        return business(p, s, timestampMs(p["updatedAt"].GetString()));
    }
    for (s = Quota; s != News; s = Slot(s + 1))
        if (p.HasMember("type") && p["type"] == types[s])
            break;
    if (s == News) {
        s = Count;
        return "TYPE";
    }
    if (s == GitHub && n > GitHubMaxBytes)
        return "SIZE";
    if (s == ComputerMusic && p.HasMember("source") && p["source"] == "phone")
        s = PhoneMusic;
    // Some older producers omit an unknown reset. Canonical V1 uses an explicit null.
    if (s == Quota && p.HasMember("data") && p["data"].IsObject()) {
        for (const char *key : {"fiveHour", "weekly"}) {
            auto window = p["data"].FindMember(key);
            if (window != p["data"].MemberEnd() && window->value.IsObject() &&
                !window->value.HasMember("resetAt"))
                window->value.AddMember("resetAt", V(), p.GetAllocator());
        }
    }
    bool (*const checks[])(const V &) = {codexQuota,    codexUsage,        codexFeed,
                                         musicCurrent,  musicCurrent,      weatherCurrent,
                                         calendarToday, environmentIndoor, deviceStatus, githubRepositories};
    if (!checks[s](p))
        return "SCHEMA";
    return business(p, s, timestampMs(p["updatedAt"].GetString()));
}
const char *validate(const char *raw, size_t n, Doc &p, Slot &s) {
    if (n > 65536) return "SIZE";
    return parseDocument(raw, n, p) ? validateValue(n, p, s) : "JSON";
}
void Receiver::configure(std::string provider, std::string place, std::string calendar, bool follow) {
    if (weatherProvider != provider || weatherPlace != place || followWeather != follow)
        entries[Weather] = Entry();
    if (calendarSource != calendar)
        entries[Calendar] = Entry();
    followWeather = follow;
    weatherProvider = provider;
    weatherPlace = place;
    calendarSource = calendar;
}
const char *Receiver::acceptNews(std::unique_ptr<Doc> doc, Origin origin, int64_t now,
                                 bool online, bool *contentChanged) {
    auto &p = *doc;
    if (!p.IsObject()) return "JSON";
    for (auto member = p.MemberBegin(); member != p.MemberEnd(); ++member)
        if (p.FindMember(member->name) != member)
            return "JSON";
    if (!p.HasMember("type") || p["type"] != "news.rss")
        return "TYPE";
    if (!p.HasMember("schemaVersion") || !number(p["schemaVersion"], 1, 1, true))
        return "VERSION";
    if (!p.HasMember("state") || !p.HasMember("items") || !p["items"].IsArray() ||
        p["items"].Size() > 20 || (p.HasMember("usingCache") && !p["usingCache"].IsBool()))
        return "SCHEMA";
    const auto &state = p["state"];
    NewsState next;
    if (state == "unconfigured") next = NewsState::Unconfigured;
    else if (state == "pending") next = NewsState::Pending;
    else if (state == "ready" || state == "unchanged") next = NewsState::Ready;
    else if (state == "empty") next = NewsState::Empty;
    else if (state == "partial_failure") next = NewsState::Partial;
    else if (state == "failed") next = NewsState::Failed;
    else if (state == "config_error") next = NewsState::ConfigError;
    else return "SCHEMA";

    int64_t at = UnknownTime, observation = UnknownTime;
    for (auto field : {"updatedAt", "checkedAt"}) {
        if (!p.HasMember(field) || p[field].IsNull())
            continue;
        if (!validStamp(p[field]))
            return "SCHEMA";
        const auto stamp = timestampMs(p[field].GetString());
        if (now != UnknownTime && stamp > now + 120000)
            return "FUTURE_PACKET";
        if (!strcmp(field, "updatedAt")) at = stamp;
        else observation = stamp;
    }
    if (observation == UnknownTime)
        observation = at;
    auto &items = p["items"];
    const bool hasItems = !items.Empty();
    if (hasItems && (next == NewsState::Empty || next == NewsState::Unconfigured))
        return "SCHEMA";
    for (auto row = items.Begin(); row != items.End();) {
        if (!row->IsObject() || !unique(*row) ||
            !row->HasMember("id") || !validString((*row)["id"], 1, 64) ||
            !row->HasMember("title") || !validString((*row)["title"], 1, 160)) {
            row = items.Erase(row);
            continue;
        }
        bool duplicate = false;
        for (auto previous = items.Begin(); previous != row; ++previous)
            duplicate |= (*previous)["id"] == (*row)["id"];
        if (duplicate) {
            row = items.Erase(row);
            continue;
        }
        const char *keys[] = {"source", "category", "summary", "language", "url"};
        const int caps[] = {64, 32, 180, 16, 1024};
        for (int i = 0; i < 5; ++i)
            if (row->HasMember(keys[i]) && !validString((*row)[keys[i]], 1, caps[i]))
                row->RemoveMember(keys[i]);
        if (row->HasMember("publishedAt") && !validStamp((*row)["publishedAt"]))
            row->RemoveMember("publishedAt");
        if (row->HasMember("url")) {
            const auto &url = (*row)["url"];
            if (url.GetStringLength() != strlen(url.GetString()) ||
                (strncmp(url.GetString(), "https://", 8) && strncmp(url.GetString(), "http://", 7)))
                row->RemoveMember("url");
        }
        ++row;
    }
    if (hasItems && items.Empty())
        return "NEWS_ITEMS";

    auto &entry = entries[News];
    if (origin == Origin::Cache && entry.packet && observation <= newsObservation)
        return "OLD_PACKET";
    const bool usable = next == NewsState::Ready || next == NewsState::Empty || !items.Empty();
    const bool cached = (p.HasMember("usingCache") && p["usingCache"].GetBool()) ||
                        next == NewsState::Failed || next == NewsState::ConfigError ||
                        next == NewsState::Pending;
    newsState = next;
    newsFault = NewsFault::None;
    entry.online = usable && online && !cached && origin == Origin::Bridge;
    if (next == NewsState::Unconfigured) {
        entry = Entry{};
        newsObservation = UnknownTime;
        return "OK";
    }
    if (!usable)
        return "OK"; // A failure with no replacement must keep the last accepted list.
    if (contentChanged)
        *contentChanged = !entry.packet || (*entry.packet)["items"] != items || entry.at != at;
    entry.at = at;
    newsObservation = observation;
    entry.packet = std::move(doc);
    return "OK";
}
const char *Receiver::accept(const char *raw, size_t n, Slot expected, Origin origin, int64_t now,
                             bool online, bool sourceStale, bool *contentChanged,
                             std::unique_ptr<Doc> doc, void (*bindWeather)(const V &),
                             bool *musicHeartbeat) {
    if (contentChanged) *contentChanged = false;
    if (musicHeartbeat) *musicHeartbeat = false;
    try {
        if (origin == Origin::Phone && expected != Calendar && expected != GitHub) return "SOURCE";
        if (expected == News && origin == Origin::Local) return "SOURCE";
        if (n > (expected == News ? NewsMaxBytes : 65536)) return "SIZE";
        // BLE hands over its owning DOM. HTTP/cache still use this same parser.
        if (!doc) {
            doc.reset(new Doc);
            if (!parseDocument(raw, n, *doc)) return "JSON";
        }
        if (expected == News)
            return acceptNews(std::move(doc), origin, now, online, contentChanged);
        Slot slot;
        auto result = validateValue(n, *doc, slot, origin == Origin::Phone);
        if (strcmp(result, "OK"))
            return result;
        auto &p = *doc;
        if (slot != expected || (origin == Origin::Bridge && !bridgeSlot(slot)))
            return "SOURCE";
        if (slot == Weather) {
            if (bindWeather && origin == Origin::Bridge) bindWeather(p);
            const auto &name = p["location"]["name"];
            if (!selected(Weather) || p["provider"] != weatherProvider.c_str() ||
                (followWeather ? origin == Origin::Local ||
                                 !WeatherConfig::visibleLabel(name.GetString(), name.GetStringLength(), 128)
                               : name != weatherPlace.c_str()))
                return "SOURCE";
        }
        if (origin == Origin::Phone &&
            (p["source"] != "phone" || (slot == Calendar && !selected(Calendar)))) return "SOURCE";
        if (slot == Calendar && origin != Origin::Phone && p["source"] != calendarSource.c_str())
            return "SOURCE";
        auto at = timestampMs(p["updatedAt"].GetString());
        if (now != UnknownTime && at > now + 120000)
            return "FUTURE_PACKET";
        if (slot == Weather && followWeather && origin == Origin::Bridge &&
            (sourceStale || (now != UnknownTime && now - at >= 3600000)))
            return "EXPIRED_WEATHER";
        auto &e = entries[slot];
        // Once the RTC is trusted, an impossible provisional watermark must not block
        // a newly validated packet from this source.
        bool invalidWatermark = e.provisionalTime && now != UnknownTime && e.at > now + 120000;
        if (e.packet && !invalidWatermark) {
            if (at < e.at)
                return "OLD_PACKET";
            if (at == e.at) {
                if (*e.packet != p)
                    return "CONFLICT";
                e.online = online && origin != Origin::Cache;
                e.sourceStale = sourceStale;
                if (now != UnknownTime)
                    e.provisionalTime = false;
                return "DUPLICATE";
            }
        }
        // A newer music timestamp can change the selected source even when
        // the payload matches. Compare before replacing the owning document.
        const bool sameMusic = musicHeartbeat && (slot == ComputerMusic || slot == PhoneMusic) &&
            e.packet && (*e.packet)["provider"] == p["provider"] && (*e.packet)["data"] == p["data"];
        const auto oldMusic = sameMusic ? music(now) : Count;
        const auto oldQuality = sameMusic ? quality(slot, now) : Quality::Empty;
        const bool different = slot != GitHub || !e.packet || (*e.packet)["data"] != p["data"];
        if (different)
            e.contentAt = at;
        if (contentChanged)
            *contentChanged = different;
        e.packet = std::move(doc);
        e.provisionalTime = now == UnknownTime;
        e.sourceStale = sourceStale;
        e.at = at;
        e.online = online && origin != Origin::Cache;
        if (sameMusic)
            *musicHeartbeat = oldMusic == music(now) && oldQuality == quality(slot, now);
        return "OK";
    } catch (const std::bad_alloc &) {
        return "MEMORY";
    }
}
Quality Receiver::quality(Slot s, int64_t now) const {
    static const int seconds[] = {600, 1800, 900, 60, 60, 3600, 1800, 300, 300, 1800};
    const auto &e = entries[s];
    if (!e.packet)
        return Quality::Empty;
    if (s == News)
        return e.online ? Quality::Live : Quality::Cached;
    if (now == UnknownTime || e.at > now + 120000)
        return Quality::Cached;
    if (e.sourceStale || ((s == Usage || s == Calendar) && !currentDay(s, now)) ||
        now - e.at >= seconds[s] * 1000LL)
        return Quality::Stale;
    return e.online ? Quality::Live : Quality::Cached;
}
const char *label(Quality q) {
    const char *const values[] = {"--", "live", "cache", "stale"};
    return values[int(q)];
}
Slot Receiver::music(int64_t now) const {
    Slot best = Count;
    int rank = -1;
    for (Slot s : {ComputerMusic, PhoneMusic}) {
        const auto &e = entries[s];
        if (!e.packet)
            continue;
        auto q = quality(s, now);
        auto &state = (*e.packet)["data"]["playbackState"];
        int r = q == Quality::Live ? 10 + (state == "playing" ? 2 : state == "paused" ? 1 : 0) : 0;
        if (r > rank || (r == rank && e.at > entries[best].at)) {
            rank = r;
            best = s;
        }
    }
    return best;
}
bool Receiver::currentDay(Slot s, int64_t now) const {
    if ((s != Calendar && s != Usage) || !entries[s].packet || now == UnknownTime)
        return false;
    int zone = offset((*entries[s].packet)["data"]);
    return localDay(entries[s].at, zone) == localDay(now, zone);
}
} // namespace Sync
