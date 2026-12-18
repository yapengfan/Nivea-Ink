#include "bridge_client.h"
#include "ble_server.h"
#include "pairing_config.h"
#include "weather_config.h"
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>
#include "bridge_http.h"
#include "bridge_poll.h"
#include "bridge_delivery.h"
#include "cache_record.h"
#include "calendar_range.h"
#include "sync_view.h"
#include "sync_refresh.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp32s3/rom/miniz.h>
#include "cache_spiffs.h"
#include <esp_heap_caps.h>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>
#include <strings.h>

namespace BridgeClient {
using namespace Sync;
namespace {
PageChanges changes; // Application task only, including Calendar replies.
Config cfg;
WeatherConfig::Record weather; // Immutable after worker startup.
Receiver receiver;
Projection view;
Preferences prefs;
bool fsReady = false, nvsReady = false;
const char *mountState = "Not checked";
const char *const paths[] = {"codex/quota", "codex/usage",     "codex/feed",    "music/current",
                             "music/phone", "weather/current", "calendar/today",
                             nullptr, nullptr, "github/repositories", "news/rss"};
static_assert(sizeof(paths) / sizeof(*paths) == Count, "Missing product endpoint");
struct Reply {
    Slot slot;
    char *body;
    int size;
    bool online, stale;
    uint32_t id;
    int http;
};
QueueHandle_t queue = nullptr, calendarMailbox = nullptr;
struct CalendarRangeReply {
    CalendarEvents::Request key;
    Reply wire;
};
QueueHandle_t calendarRequest = nullptr, calendarRangeReply = nullptr;
CalendarEvents::Cache *rangeCache = nullptr;
std::atomic<unsigned> queuePeak{0};
std::atomic<uint32_t> applied{0}; // Single consumer acknowledges after projection.

enum Link { Unconfigured, Joining, Offline, Syncing, Paired, Denied, Failure, Backpressure };
std::atomic<int> link{Unconfigured};
const char *const links[] = {"Not configured",    "Connecting", "Offline",
                             "Synchronizing",     "Paired",     "Pairing rejected",
                             "Bridge unavailable", "Waiting for receiver"};
bool enabled(Slot s) {
    return s == Weather ? receiver.selected(Weather) : s == Calendar ? cfg.calendar[0] : true;
}
bool privateHost(const char *s) {
    IPAddress ip;
    if (!ip.fromString(s) || ip.toString() != s)
        return false;
    return ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) ||
           (ip[0] == 192 && ip[1] == 168);
}
template <size_t N>
bool field(const rapidjson::Document &d, const char *key, char (&out)[N], bool required) {
    if (!d.HasMember(key))
        return !required;
    auto &v = d[key];
    if (!v.IsString() || v.GetStringLength() >= N || (required && !v.GetStringLength()))
        return false;
    for (unsigned i = 0; i < v.GetStringLength(); ++i)
        if ((unsigned char)v.GetString()[i] < 32)
            return false;
    memcpy(out, v.GetString(), v.GetStringLength() + 1);
    return true;
}
bool savePair(const rapidjson::Document &d);
bool configure(char *line) {
    rapidjson::Document d;
    d.ParseInsitu<rapidjson::kParseValidateEncodingFlag | rapidjson::kParseIterativeFlag>(line);
    if (d.HasParseError() || !d.IsObject() || !d.HasMember("command")) {
        Serial.println("[CONFIG] invalid command");
        return false;
    }
    if (d["command"] == "calendar.get" || d["command"] == "calendar.set")
        return CalendarConfig::command(d, cfg, nvsReady, prefs,
                                       [](const char *response) { Serial.println(response); });
    if (d["command"] == "weather.get" && d.MemberCount() == 1) {
        rapidjson::StringBuffer json;
        rapidjson::Writer<rapidjson::StringBuffer> w(json);
        w.StartObject();
        w.Key("paired"); w.Bool(cfg.generation != 0);
        w.Key("mode"); w.String(weather.follow ? "follow_bridge" : "fixed");
        w.Key("provider"); w.String(weather.provider);
        if (weather.place[0]) { w.Key("place"); w.String(weather.place); }
        w.EndObject();
        Serial.println(json.GetString());
        return false;
    }
    if (d["command"] == "weather.set") {
        auto action = WeatherConfig::save(prefs, d, weather, cfg.generation, cfg.provider, cfg.place);
        if (action == WeatherConfig::Change::Same) {
            Serial.println("[WEATHER] unchanged");
            return false;
        }
        if (action != WeatherConfig::Change::Save) {
            Serial.println("[WEATHER] rejected or save failed");
            return false;
        }
        Serial.println("[WEATHER] saved; restarting");
        return true;
    }
    if (d["command"] != "pair") {
        Serial.println("[CONFIG] unknown command");
        return false;
    }
    bool paired = savePair(d);
    Serial.println(paired ? "[PAIR] saved; restarting" : "[PAIR] invalid configuration");
    return paired;
}
bool savePair(const rapidjson::Document &d) {
    Config c;
    if (!field(d, "ssid", c.ssid, true) || !field(d, "password", c.password, false) ||
        !field(d, "host", c.host, true) || !field(d, "token", c.token, true) ||
        !field(d, "calendar", c.calendar, false) || !field(d, "provider", c.provider, false) ||
        !field(d, "place", c.place, false) || !privateHost(c.host) ||
        !d.HasMember("rtcOffsetMinutes") || !d["rtcOffsetMinutes"].IsInt())
        return false;
    c.rtcOffset = d["rtcOffsetMinutes"].GetInt();
    if (c.rtcOffset < -840 || c.rtcOffset > 840 ||
        (c.calendar[0] && strcmp(c.calendar, "phone") && strcmp(c.calendar, "computer")) ||
        (bool(c.provider[0]) != bool(c.place[0])))
        return false;
    if (d.HasMember("port")) {
        auto &p = d["port"];
        if (!p.IsUint() || !p.GetUint() || p.GetUint() > 65535)
            return false;
        c.port = p.GetUint();
    }
    c.generation = esp_random() | 1;
    return nvsReady && prefs.putBytes("config1", &c, sizeof c) == sizeof c;
}
void provisioning() {
    static char buf[2048];
    static size_t used = 0;
    static bool overflow = false;
    for (int i = 0; i < 128 && Serial.available() > 0; ++i) {
        int ch = Serial.read();
        if (ch == '\r')
            continue;
        if (ch == '\n') {
            buf[used] = 0;
            if (overflow) Serial.println("[CONFIG] invalid input");
            bool ok = !overflow && configure(buf);
            memset(buf, 0, sizeof buf);
            used = 0;
            overflow = false;

            if (ok) {
                Serial.flush();
                ESP.restart();
            }
            continue;
        }
        if (used + 1 < sizeof buf && ch > 0)
            buf[used++] = ch;
        else
            overflow = true;
    }
}
int64_t utc(const RtcReading &r) {
    return rtcUtc(r, cfg.rtcOffset);
}
char *buffer(int n) {
    return static_cast<char *>(heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}
constexpr size_t NvsPayload = 2200;
int nextCopy[Count]{};
void cacheKey(Slot s, int copy, char *name, bool legacy = false) {
    if (s == Weather && !legacy) {
        snprintf(name, 16, "/weather2%c", copy ? 'B' : 'A');
        return;
    }
    if (s == Weather && weather.revision) {
        snprintf(name, 16, "/weather1%c", copy ? 'B' : 'A');
        return;
    }
    snprintf(name, 16, "/nivea%d%c", int(s), copy ? 'B' : 'A');
}
void restoreOne(Slot s, bool fromFs, int copy, int64_t now, bool legacy = false) {
    if (!cacheAllowed(s, fromFs, 1))
        return;
    char name[16];
    cacheKey(s, copy, name, legacy);
    char path[32];
    snprintf(path, sizeof path, "/spiffs%s", name);
    CacheFiles::File f(fromFs ? std::fopen(path, "rb") : nullptr, &std::fclose);
    size_t size = fromFs ? CacheFiles::length(f.get()) : prefs.getBytesLength(name + 1);
    const uint32_t revision = s == Weather ? weather.revision : 0;
    const size_t headerSize = CacheEnvelope::size(revision);
    if (size <= headerSize || size > (fromFs ? cacheWireLimit(s) : NvsPayload) + headerSize)
        return;
    auto blob = std::unique_ptr<char, decltype(&free)>(buffer(size), free);
    if (!blob)
        return;
    size_t count = fromFs ? std::fread(blob.get(), 1, size, f.get()) : prefs.getBytes(name + 1, blob.get(), size);
    CacheHeader h;
    if (count != size)
        return;
    if (!CacheEnvelope::decode(blob.get(), count, cfg.generation, revision, h) || h.length > cacheWireLimit(s))
        return;
    char *raw = blob.get() + headerSize;
    std::unique_ptr<char, decltype(&free)> unpacked(nullptr, free);
    size_t in = size - headerSize, out = h.length;
    if (!fromFs) {
        unpacked.reset(buffer(h.length));
        if (!unpacked)
            return;
        auto ctx = std::unique_ptr<tinfl_decompressor, decltype(&free)>(
            reinterpret_cast<tinfl_decompressor *>(buffer(sizeof(tinfl_decompressor))), free);
        if (!ctx)
            return;
        tinfl_init(ctx.get());
        auto dest = reinterpret_cast<mz_uint8 *>(unpacked.get());
        if (tinfl_decompress(ctx.get(), (mz_uint8 *)raw, &in, dest, dest, &out,
                             TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) != TINFL_STATUS_DONE ||
            out != h.length || in != size - headerSize)
            return;
        raw = unpacked.get();
    } else if (in != h.length)
        return;
    if (restorePacket(receiver, s, cfg.generation, h, raw, out,
                      mz_crc32(0, (const mz_uint8 *)raw, out), now) && fromFs && !legacy)
        nextCopy[s] = 1 - copy;
}
bool persist(Slot s, const char *raw, unsigned n) {
    if (!cacheAllowed(s, fsReady, n))
        return false;
    CacheEnvelope h{{cfg.generation, n, uint32_t(mz_crc32(0, (const mz_uint8 *)raw, n))}, s == Weather ? weather.revision : 0};
    const size_t headerSize = CacheEnvelope::size(h.revision);
    char name[16];
    cacheKey(s, fsReady ? nextCopy[s] : 0, name);
    if (fsReady) {
        char path[32];
        snprintf(path, sizeof path, "/spiffs%s", name);
        bool ok = CacheFiles::write(std::fopen(path, "wb"), &h, headerSize, raw, n);
        if (ok)
            nextCopy[s] = 1 - nextCopy[s];
        return ok;
    }
    // A bounded, compressed NVS blob leaves space for Wi-Fi and pairing settings.
    auto blob = std::unique_ptr<char, decltype(&free)>(buffer(headerSize + NvsPayload), free);
    auto ctx = std::unique_ptr<tdefl_compressor, decltype(&free)>(
        reinterpret_cast<tdefl_compressor *>(buffer(sizeof(tdefl_compressor))), free);
    if (!blob || !ctx)
        return false;
    size_t in = n, out = NvsPayload;
    if (tdefl_init(ctx.get(), nullptr, nullptr, 64) != TDEFL_STATUS_OKAY ||
        tdefl_compress(ctx.get(), raw, &in, blob.get() + headerSize, &out, TDEFL_FINISH) !=
            TDEFL_STATUS_DONE ||
        in != n)
        return false;
    memcpy(blob.get(), &h, headerSize);
    return prefs.putBytes(name + 1, blob.get(), out + headerSize) == out + headerSize;
}
// A single worker owns sockets and Wi-Fi. Every read shares one absolute deadline.
int fetch(const char *path, Reply &reply, int maxBody = 65536, bool allowNoData = false) {
    WiFiClient socket;
    IPAddress ip;
    ip.fromString(cfg.host);
    if (!socket.connect(ip, cfg.port, 1400))
        return -1;
    char header[512];
    int length = snprintf(header, sizeof header,
                          "GET /api/v1/%s HTTP/1.0\r\nHost: %s:%u\r\nAuthorization: Bearer "
                          "%s\r\nX-Nivea-Weather: forecast-v1\r\nConnection: close\r\n\r\n",
                          path, cfg.host, cfg.port, cfg.token);
    if (length < 0 || size_t(length) >= sizeof header)
        return -2;
    if (socket.write((uint8_t *)header, length) != size_t(length))
        return -1;
    memset(header, 0, sizeof header);
    return readResponse(
        socket, reply, []() { return millis(); }, [](unsigned n) { delay(n); }, buffer, maxBody, allowNoData);
}
void pollRange(CalendarEvents::Request &last, uint32_t &lastPoll, bool reconnecting) {
    CalendarEvents::Request key;
    if (!calendarRequest || xQueuePeek(calendarRequest, &key, 0) != pdTRUE || key.offset < 0) {
        last = {};
        return;
    }
    if (!reconnecting && key == last && millis() - lastPoll < 60000)
        return;
    char path[100];
    snprintf(path, sizeof path, "calendar/range?first=%ld&day=%ld&offset=%ld",
             long(key.first), long(key.day), long(key.offset));
    CalendarRangeReply r{key, {}};
    r.wire.http = fetch(path, r.wire, CalendarEvents::MaxBody, true);
    if (xQueueSend(calendarRangeReply, &r, 0) == pdTRUE) {
        last = key;
        lastPoll = millis();
    } else
        free(r.wire.body);
}
// This BLE delivery callback runs inside the application task's BleServer::poll.
bool enqueueBleReply(Reply &reply) {
    if (xQueueSend(queue, &reply, 0) != pdTRUE) {
        free(reply.body);
        return false;
    }
    const unsigned depth = uxQueueMessagesWaiting(queue);
    unsigned peak = queuePeak.load();
    while (depth > peak && !queuePeak.compare_exchange_weak(peak, depth)) {}
    return true;
}
// Transfer ownership to the existing main-loop Receiver queue.
bool receiveBle(const char *data, size_t size) {
    if (!queue || !data || !size || size > 65536) return false;
    rapidjson::Document d;
    d.Parse<rapidjson::kParseValidateEncodingFlag>(data, size);
    if (d.HasParseError() || !d.IsObject() || !d.HasMember("type") || !d["type"].IsString()) return false;
    if (d["type"] == "nivea.quota.snapshot") {
        // Transport-only envelope. The embedded V1 quota packet still passes
        // through the normal Receiver validation, timestamp and cache rules.
        if (!d.HasMember("payload") || !d["payload"].IsObject()) return false;
        const auto &p = d["payload"];
        if (!p.HasMember("status") || !p["status"].IsString() ||
            !(p["status"] == "live" || p["status"] == "cached" || p["status"] == "stale") ||
            !p.HasMember("snapshot") || !p["snapshot"].IsObject()) return false;
        const auto &packet = p["snapshot"];
        if (!packet.HasMember("type") || packet["type"] != "codex.quota") return false;
        rapidjson::StringBuffer serialized;
        rapidjson::Writer<rapidjson::StringBuffer> writer(serialized);
        packet.Accept(writer);
        if (serialized.GetSize() > 65536) return false;
        char *body = buffer(serialized.GetSize());
        if (!body) return false;
        memcpy(body, serialized.GetString(), serialized.GetSize() + 1);
        Reply reply{Quota, body, int(serialized.GetSize()),
                    p["status"] == "live", p["status"] == "stale", 0, 200};
        return enqueueBleReply(reply);
    }
    if (d["type"] == "nivea.calendar.snapshot" || d["type"] == "nivea.usage.observation") {
        if (!d.HasMember("payload") || !d["payload"].IsObject()) return false;
        rapidjson::StringBuffer serialized;
        rapidjson::Writer<rapidjson::StringBuffer> writer(serialized);
        d["payload"].Accept(writer);
        char *body = buffer(serialized.GetSize());
        if (!body) return false;
        memcpy(body, serialized.GetString(), serialized.GetSize()+1);
        if (d["type"] == "nivea.calendar.snapshot") {
            CalendarSnapshot snapshot;
            bool ok = calendarMailbox && readCalendarSnapshot(body, serialized.GetSize(), snapshot);
            free(body);
            return ok && xQueueOverwrite(calendarMailbox, &snapshot) == pdTRUE;
        }
        Reply reply{Count, body, int(serialized.GetSize()), true, false, 0, 200};
        return enqueueBleReply(reply);
    }
    if (d["type"] == "nivea.calendar.range") {
        if (!calendarRangeReply || !d.HasMember("payload") || !d["payload"].IsObject()) return false;
        const auto &v = d["payload"];
        if (!v.HasMember("first") || !v["first"].IsInt() || !v.HasMember("day") || !v["day"].IsInt() || !v.HasMember("offset") || !v["offset"].IsInt()) return false;
        rapidjson::StringBuffer serialized;
        rapidjson::Writer<rapidjson::StringBuffer> writer(serialized);
        v.Accept(writer);
        if (serialized.GetSize() > CalendarEvents::MaxBody) return false;
        char *body = buffer(serialized.GetSize());
        if (!body) return false;
        memcpy(body, serialized.GetString(), serialized.GetSize()+1);
        CalendarRangeReply reply{};
        reply.key.first = v["first"].GetInt(); reply.key.day = v["day"].GetInt(); reply.key.offset = v["offset"].GetInt();
        reply.wire = {Count, body, int(serialized.GetSize()), true, false, 0, 200};
        if (xQueueSend(calendarRangeReply, &reply, 0) != pdTRUE) { free(body); return false; }
        return true;
    }
    Slot slot = Count;
    for (int i = 0; i < Count; ++i) {
        if (bridgeSlot(Slot(i)) && d["type"] == types[i]) { slot = Slot(i); break; }
    }
    if (slot == ComputerMusic && d.HasMember("source") && d["source"] == "phone") slot = PhoneMusic;
    if (slot == Count) return false;
    char *copy = buffer(size);
    if (!copy) return false;
    memcpy(copy, data, size);
    copy[size] = 0;
    Reply msg{slot, copy, int(size), true, false, 0, 200};
    if (!enqueueBleReply(msg)) return false;
    link = Paired;
    return true;
}
void worker(void *) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    uint32_t retry = 1000, issued = 0, lastCalendarPoll = 0, lastNewsPoll = 0;
    bool calendarPolled = false, newsPolled = false;
    CalendarEvents::Request rangePolled;
    uint32_t lastRangePoll = 0;
    for (;;) {
        if (WiFi.status() != WL_CONNECTED) {
            link = Joining;
            WiFi.begin(cfg.ssid, cfg.password);
            for (unsigned i = 0; i < 80 && WiFi.status() != WL_CONNECTED; ++i)
                delay(100);
            if (WiFi.status() != WL_CONNECTED) {
                link = Offline;
                delay(retry);
                retry = std::min(60000u, retry * 2);
                continue;
            }
        }
        const bool reconnecting = link.load() != Paired;
        if (reconnecting)
            link = Syncing;
        Reply probe{};
        int result = fetch("health", probe, 512);
        if (result == 200 && !healthy(probe.body, probe.size))
            result = -2;
        free(probe.body);
        if (result == 200) {
            pollRange(rangePolled, lastRangePoll, reconnecting);
            auto request = [&](Slot slot, const char *path, int limit) {
                Reply msg{slot, nullptr, 0, false};
                msg.id = ++issued;
                if (slot == News) {
                    newsPolled = true;
                    lastNewsPoll = millis();
                }
                const int code = fetch(path, msg, limit, slot == News);
                msg.http = code;
                if (code != 200) {
                    free(msg.body);
                    msg.body = nullptr;
                    msg.online = false;
                }
                Serial.printf("[SYNC] id=%u %s http=%d\n", msg.id, path, code);
                deliver([&] { return xQueueSend(queue, &msg, pdMS_TO_TICKS(250)) == pdTRUE; },
                        [&] {
                            queuePeak = 3;
                            link = Backpressure;
                            Serial.printf("[SYNC] id=%u delivery=waiting\n", msg.id);
                        });
                queuePeak = std::max(queuePeak.load(), unsigned(uxQueueMessagesWaiting(queue)));
                Serial.printf("[SYNC] id=%u delivery=queued\n", msg.id);
                return code;
            };
            result = pollModules(
                [&](Slot slot) {
                    return enabled(slot) && (slot != News || reconnecting || !newsPolled ||
                                             millis() - lastNewsPoll >= 60000);
                },
                [&](Slot slot) { return request(slot, paths[slot], int(cacheWireLimit(slot))); },
                []() { return WiFi.status() == WL_CONNECTED; });
            // Count identifies the optional projection reply. It is never a Receiver slot.
            if (result == 200 && request(Count, "codex/usage-today", UsageTodayMaxBody) == 401)
                result = 401;
        }
        if (calendarMailbox && result == 200 && (!calendarPolled || millis() - lastCalendarPoll >= 60000)) {
            calendarPolled = true;
            lastCalendarPoll = millis();
            Reply snapshot{};
            CalendarSnapshot calendar;
            if (fetch("snapshot", snapshot, CalendarSnapshotMaxBytes, true) == 200 &&
                readCalendarSnapshot(snapshot.body, snapshot.size, calendar))
                xQueueOverwrite(calendarMailbox, &calendar);
            free(snapshot.body);
        }
        // No new round can overtake its last receiver acknowledgement.
        uint32_t waitStart = millis();
        while (applied.load() != issued) {
            if (millis() - waitStart >= 250)
                link = Backpressure;
            delay(10);
        }
        if (WiFi.status() != WL_CONNECTED)
            result = -1;
        bool failed = result != 200;
        link = result == 401 ? Denied : failed ? Failure : Paired;
        if (!failed)
            retry = 1000;
        uint32_t wait = failed ? retry : 15000;
        if (failed)
            retry = std::min(60000u, retry * 2);
        const auto waitStarted = millis();
        while (millis() - waitStarted < wait && WiFi.status() == WL_CONNECTED) {
            if (!failed && calendarRequest)
                pollRange(rangePolled, lastRangePoll, false);
            delay(250);
        }
    }
}
void invalidate(ProductData &ui) {
    for (Page p : {Page::Overview, Page::Feed, Page::Music, Page::Today, Page::GitHub, Page::News})
        ui.changed(p, RefreshSource::SyncBatch);
}
} // namespace
void loadDisplayFaults(ProductData &ui) {
    Preferences diagnostics;
    if (diagnostics.begin("nivea-diag", true))
        ui.displayFaults = diagnostics.getUInt("epd-faults", 0);
}
void recordDisplayFault(ProductData &ui) {
    ++ui.displayFaults;
    Preferences diagnostics;
    if (diagnostics.begin("nivea-diag", false))
        diagnostics.putUInt("epd-faults", ui.displayFaults);
}
void sampleDiagnostics(ProductData &ui) {
    ui.queuePeak = queuePeak.load();
    ui.fsMounted = fsReady;
    ui.cacheMount = mountState;
    ui.nvsFreeEntries = nvsReady ? prefs.freeEntries() : 0;
    ui.nvsCache = cfg.generation && nvsReady && !fsReady;
    size_t total = 0, used = 0;
    ui.fsFree = fsReady && esp_spiffs_info("spiffs", &total, &used) == ESP_OK && total >= used ? total - used : 0;
    ui.queued = queue ? uxQueueMessagesWaiting(queue) : 0;
}
void begin(ProductData &ui) {
    nvsReady = prefs.begin("nivea-sync", false);
    if (!nvsReady || prefs.getBytesLength("config1") != sizeof cfg ||
        prefs.getBytes("config1", &cfg, sizeof cfg) != sizeof cfg ||
        !memchr(cfg.provider, 0, sizeof cfg.provider) || !memchr(cfg.place, 0, sizeof cfg.place)) {
        cfg = Config{};
        cfg.generation = 1;
        memcpy(cfg.calendar, "computer", sizeof "computer");
    }
    if (!cfg.generation) {
        cfg.generation = 1;
        memcpy(cfg.calendar, "computer", sizeof "computer");
    }
    WeatherConfig::load(prefs, cfg.generation, cfg.provider, cfg.place, weather);
    receiver.configure(weather.provider, weather.place, cfg.calendar, weather.follow);
    SpiffsVolume volume;
    const auto *partition = volume.partition();
    const auto outcome = CacheMount::initialize(volume, partition);
    fsReady = CacheMount::ready(outcome);
    mountState = CacheMount::describe(outcome);
    ui.githubCache = fsReady ? "SPIFFS" : "RAM only";
    if (partition)
        Serial.printf("[CACHE] label=spiffs addr=0x%x capacity=%u mount=%s\n",
                      unsigned(partition->address), unsigned(partition->size), mountState);
    else
        Serial.println("[CACHE] spiffs partition absent");
    if (fsReady) {
        size_t total = 0, used = 0;
        if (esp_spiffs_info("spiffs", &total, &used) == ESP_OK)
            Serial.printf("[CACHE] SPIFFS total=%u used=%u bytes\n", unsigned(total), unsigned(used));
    }
    else
        Serial.printf("[CACHE] NVS free_entries=%u compressed_limit=%u bytes\n",
                      unsigned(prefs.freeEntries()), unsigned(NvsPayload));
    for (int i = 0; i < Count; ++i)
        if (bridgeSlot(Slot(i)) && enabled(Slot(i))) {
            auto now = utc(ui.rtc);
            if (fsReady) {
                restoreOne(Slot(i), true, 0, now);
                restoreOne(Slot(i), true, 1, now);
            }
            // Legacy NVS may be the only (or newest) valid copy after a backend transition.
            restoreOne(Slot(i), false, 0, now);
            if (i == Weather && !receiver.entries[Weather].packet) {
                if (fsReady) {
                    restoreOne(Weather, true, 0, now, true);
                    restoreOne(Weather, true, 1, now, true);
                }
                restoreOne(Weather, false, 0, now, true);
            }
        }
    view.update(ui, receiver, utc(ui.rtc));
    for (const auto &entry : receiver.entries)
        if (entry.packet) ++ui.restored;
    invalidate(ui);
    queue = xQueueCreate(3, sizeof(Reply));
    if (!strcmp(cfg.calendar, "computer")) {
        ui.calendarEventsConfigured = true;
        calendarMailbox = xQueueCreate(1, sizeof(CalendarSnapshot));
        auto *memory = heap_caps_malloc(sizeof(CalendarEvents::Cache), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (memory) {
            calendarRangeReply = xQueueCreate(1, sizeof(CalendarRangeReply));
            if (calendarRangeReply)
                calendarRequest = xQueueCreate(1, sizeof(CalendarEvents::Request));
            if (calendarRequest) {
                rangeCache = new (memory) CalendarEvents::Cache{};
                ui.calendarEvents = rangeCache;
            } else {
                if (calendarRangeReply) {
                    vQueueDelete(calendarRangeReply);
                    calendarRangeReply = nullptr;
                }
                free(memory);
            }
        }
    }
    link = Joining;
    if (queue) BleServer::begin(receiveBle);
    else link = Failure;
}
void pollCalendar(ProductData &ui, const Navigation &nav, uint32_t now) {
    if (!calendarRequest)
        return;
    static CalendarEvents::Request requested;
    static auto lastStatus = CalendarEvents::Status::Loading;
    static uint32_t lastExpiry = 0;
    const auto key = nav.page == Page::Calendar ?
        CalendarPage::request(nav.calendar, ui.rtc) : CalendarEvents::Request{};
    ui.calendarNow = now;
    if (now - lastExpiry >= 1000) {
        rangeCache->expire(now);
        lastExpiry = now;
    }
    if (!(key == requested)) {
        requested = key;
        xQueueOverwrite(calendarRequest, &key);
        BleServer::setRequest(key.first, key.day, key.offset);
    }
    CalendarRangeReply reply{};
    if (xQueueReceive(calendarRangeReply, &reply, 0) == pdTRUE) {
        if (key == reply.key) {
            CalendarEvents::Result result{};
            if (reply.wire.http == 200 && CalendarEvents::readRange(reply.wire.body, reply.wire.size, key, result))
                rangeCache->apply(result, now);
            else
                rangeCache->fault(key);
            changes.touch(Page::Calendar, now);
        }
        free(reply.wire.body);
    }
    if (key.offset < 0)
        return;
    const auto currentLink = link.load();
    if (currentLink == Joining || currentLink == Offline || currentLink == Failure || currentLink == Denied) {
        rangeCache->fault(key);
    }
    const auto status = rangeCache->view(key, now).status;
    if (lastStatus != status) {
        if (currentLink == Failure || currentLink == Denied)
            ui.changed(Page::Calendar, RefreshSource::Link);
        else
            changes.touch(Page::Calendar, now);
    }
    lastStatus = status;
}
static uint32_t lastCheck = 0;
static constexpr uint32_t QualityCheckMs = 250;

uint32_t nextWaitMs(uint32_t now) {
    if (Serial.available() > 0 || (queue && uxQueueMessagesWaiting(queue)) ||
        (calendarMailbox && uxQueueMessagesWaiting(calendarMailbox)) ||
        (calendarRangeReply && uxQueueMessagesWaiting(calendarRangeReply)))
        return 0;
    auto wait = Deadline::sooner(changes.nextWaitMs(now), BleServer::nextWaitMs(now));
    return cfg.generation ? Deadline::sooner(wait, Deadline::after(now, lastCheck, QualityCheckMs)) : wait;
}

void poll(ProductData &ui, uint32_t now) {
    provisioning();
    BleServer::poll();
    const bool bleConnected = BleServer::connected();
    const char *bleStatus = bleConnected ? "Connected" :
                            BleServer::ready() ? "Disconnected" : "Not initialized";
    if (strcmp(ui.bleStatus, bleStatus)) {
        ui.bleStatus = bleStatus;
        changes.touch(Page::Connections, now);
    }
    if (link.load() != Failure) link = bleConnected ? Paired : Offline;
    if (!cfg.generation)
        return;
    static int previous = -1;
    int state = link.load();
    bool changed = false;
    if (state != previous) {
        bool connected = state == Paired || state == Syncing || state == Denied || state == Failure || state == Backpressure;
        ui.wifi = WiFi.status() == WL_CONNECTED ? "Connected" : "Offline";
        ui.bridge = links[state];
        if (state != Paired && state != Syncing && state != Backpressure)
            for (auto &e : receiver.entries)
                e.online = false;
        if (state == Offline || state == Joining || state == Failure || state == Denied) {
            receiver.setNewsFault(newsHttpFault(0, WiFi.status() == WL_CONNECTED));
            changes.touch(News, now);
        }
        Serial.printf("[BRIDGE] %s\n", links[state]);
        previous = state;
        if (state == Failure || state == Denied)
            ui.changed(Page::Connections, RefreshSource::Link);
        else
            changes.touch(Page::Connections, now);
        changed = true;
    }
    static WriteWindow writes[Count];
    static Reply pending[Count]{};
    static UsageObservation usageObservation;
    Reply msg;
    bool received = queue && xQueueReceive(queue, &msg, 0) == pdTRUE;
    if (received && msg.slot == Count) {
        usageObservation = msg.online ? parseUsageObservation(msg.body, msg.size) : UsageObservation{};
        free(msg.body);
        Serial.printf("[SYNC] id=%u observation=%s\n", msg.id,
                      usageObservation.tokens >= 0 ? "parsed" : "unavailable");
    } else if (received) {
        auto &e = receiver.entries[msg.slot];
        bool was = e.online;
        const auto previousNewsState = receiver.newsState;
        const auto previousNewsFault = receiver.newsFault;
        if (msg.body) {
            // A newly provisioned BLE device follows the Bridge weather provider.
            if (msg.slot == Weather && !weather.provider[0]) {
                Sync::Doc validated;
                Slot validatedSlot = Count;
                const bool validWeather = !strcmp(validate(msg.body, msg.size, validated, validatedSlot), "OK") && validatedSlot == Weather;
                rapidjson::Document packet;
                packet.Parse<rapidjson::kParseValidateEncodingFlag>(msg.body, msg.size);
                if (validWeather && !packet.HasParseError() && packet.IsObject() && packet.HasMember("provider") &&
                    packet["provider"].IsString() &&
                    packet["provider"].GetStringLength() < sizeof weather.provider &&
                    WeatherConfig::visibleLabel(packet["provider"].GetString(), packet["provider"].GetStringLength(), 64)) {
                    memcpy(weather.provider, packet["provider"].GetString(), packet["provider"].GetStringLength() + 1);
                    weather.follow = 1;
                    receiver.configure(weather.provider, weather.place, cfg.calendar, true);
                }
            }
            bool contentChanged = false;
            const char *result =
                receiver.accept(msg.body, msg.size, msg.slot, Origin::Bridge, utc(ui.rtc),
                                msg.online && state != Failure && state != Denied &&
                                    state != Offline && state != Joining,
                                msg.stale, &contentChanged);
            Serial.printf("[SYNC] id=%u receiver=%s\n", msg.id, result);
            if (!strcmp(result, "OK")) {
                changed = true;
                if (contentChanged) {
                    changes.touch(msg.slot, now);
                    if (cacheAllowed(msg.slot, fsReady, msg.size)) {
                        free(pending[msg.slot].body);
                        pending[msg.slot] = msg;
                        msg.body = nullptr;
                    }
                }
            }
            if (msg.slot == News) {
                if (strcmp(result, "OK"))
                    receiver.setNewsFault(NewsFault::Invalid);
                else if (receiver.newsState == NewsState::Unconfigured) {
                    free(pending[News].body);
                    pending[News] = {};
                }
            }
            if (!strcmp(result, "EXPIRED_WEATHER")) e.online = false;
            free(msg.body);
        } else {
            e.online = false;
            if (msg.slot == News)
                receiver.setNewsFault(newsHttpFault(msg.http, WiFi.status() == WL_CONNECTED));
            Serial.printf("[SYNC] id=%u receiver=no_body\n", msg.id);
        }
        if (was != e.online || (msg.slot == News &&
            (receiver.newsState != previousNewsState || receiver.newsFault != previousNewsFault))) {
            changed = true;
            changes.touch(msg.slot, now);
        }
    }
    for (int i = 0; i < Count; ++i) {
        auto &p = pending[i];
        if (p.body && writes[i].due(now)) {
            writes[i].started(now);
            const bool saved = persist(Slot(i), p.body, p.size);
            if (i == GitHub) {
                const char *label = saved ? "SPIFFS" : "Cache write failed / RAM";
                if (strcmp(ui.githubCache, label)) {
                    ui.githubCache = label;
                    changes.touch(GitHub, now);
                }
            }
            if (saved) {
                free(p.body);
                p.body = nullptr;
            } else
                Serial.println("[SYNC] cache write unavailable; retained in RAM");
            break;
        }
    }
    CalendarSnapshot calendar;
    if (calendarMailbox && xQueueReceive(calendarMailbox, &calendar, 0) == pdTRUE) {
        view.calendarSnapshot = calendar;
        changed = true;
        changes.touch(Calendar, now);
    }
    if (!received && !changed && now - lastCheck < QualityCheckMs)
        return;
    lastCheck = now;
    auto stamp = utc(ui.rtc);
    static Quality quality[Count];
    static bool days[2]{};
    for (int i = 0; i < Count; ++i) {
        auto q = receiver.quality(Slot(i), stamp);
        if (quality[i] != q) {
            quality[i] = q;
            changed = true;
            changes.touch(Slot(i), now);
        }
    }
    for (int i = 0; i < 2; ++i) {
        bool day = receiver.currentDay(i ? Calendar : Sync::Usage, stamp);
        if (days[i] != day) {
            days[i] = day;
            changed = true;
            changes.touch(i ? Calendar : Sync::Usage, now);
        }
    }
    static int64_t lastResetClock = UnknownTime;
    const auto previousNext = ui.nextAgendaAt;
    // Projection is current immediately. Only its physical presentation waits.
    if (changed) {
        if (view.update(ui, receiver, stamp, false))
            changes.touch(Quota, now);
    } else if (stamp != lastResetClock) {
        if (view.updateReset(ui, receiver, stamp, false))
            changes.touchReset(now);
        view.updateUpcoming(ui, receiver, stamp);
    }
    // A non-calendar packet can also advance the upcoming event at the minute boundary.
    changes.touchUpcoming(previousNext, ui.nextAgendaAt, now);
    if (state == Denied)
        usageObservation = UsageObservation{};
    if (view.updateUsageToday(ui, receiver, usageObservation, stamp)) {
        changes.touch(Sync::Usage, now);
        changed = true;
    }
    lastResetClock = stamp;
    if (received) {
        Serial.printf("[SYNC] id=%u projection=%s\n", msg.id, changed ? "updated" : "unchanged");
        applied.store(msg.id);
    }
}

void flushPageChanges(ProductData &ui, uint32_t now) {
    const auto dirty = changes.release(now);
    if (dirty)
        Serial.printf("[SYNC] page_revision_mask=0x%x\n", unsigned(dirty));
    for (int i = 0; i < int(Page::Count); ++i)
        if (dirty & (1u << i))
            ui.changed(Page(i), RefreshSource::SyncBatch);
}

bool resetOnlyPending() { return changes.resetOnly(); }
bool pendingPageChanges(Page page) { return changes.pending(page); }
void pagePresented(Page page) { changes.presented(page); }
} // namespace BridgeClient
