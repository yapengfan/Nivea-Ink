#include "bridge_client.h"
#include "services.h"
#include "ble_server.h"
#include "ble_packet.h"
#include "pairing_config.h"
#include "weather_config.h"
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>
#include "cache_record.h"
#include "calendar_range.h"
#include "phone_overlay.h"
#include "sync_view.h"
#include "sync_refresh.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp32s3/rom/miniz.h>
#include "cache_spiffs.h"
#include <esp_heap_caps.h>
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>

namespace BridgeClient {
using namespace Sync;
namespace {
PageChanges changes; // Application task only, including Calendar replies.
Config cfg;
WeatherConfig::Record weather;
Receiver receiver;
Projection view;
Preferences prefs;
bool fsReady = false, nvsReady = false;
const char *mountState = "Not checked";
struct Reply {
    Slot slot;
    char *body;
    int size;
    bool online, stale;
    uint32_t id;
    int http;
    uint32_t generation;
    bool phone;
    Doc *parsed; // FIFO is byte-copied; exactly one consumer adopts it.
};
QueueHandle_t queue = nullptr, calendarMailbox = nullptr;
struct CalendarRangeReply {
    CalendarEvents::Request key;
    uint32_t generation;
    bool phone;
    Doc *parsed;
};
QueueHandle_t calendarRangeReply = nullptr;
CalendarEvents::Cache *rangeCache = nullptr;
// Keep the desktop selections, timestamps, month cache and pending disk writes
// independent. Phone-only calendar titles and GitHub data never enter Flash.
struct MobileCalendar {
    CalendarEvents::Cache cache;
    CalendarEvents::Cache *desktop;
    CalendarSnapshot snapshot;
};
MobileCalendar *mobileCalendar = nullptr;
PhoneOverlay phoneCalendar, phoneGitHub;
const char *desktopCache = nullptr;
void restoreDesktop(ProductData &ui, uint32_t now) {
    if (phoneGitHub.restore(receiver.entries[GitHub])) {
        ui.githubCache = desktopCache;
        changes.touch(GitHub, now);
    }
    if (phoneCalendar.restore(receiver.entries[Calendar])) {
        rangeCache = mobileCalendar->desktop;
        ui.calendarEvents = rangeCache;
        view.calendarSnapshot = mobileCalendar->snapshot;
        changes.touch(Calendar, now);
        changes.touch(Page::Calendar, now);
    }
    if (mobileCalendar) {
        mobileCalendar->~MobileCalendar();
        free(mobileCalendar);
        mobileCalendar = nullptr;
    }
}
std::atomic<unsigned> queuePeak{0};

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
    if (d["command"] == "rtc.recover") {
        const bool ok = d.MemberCount() == 2 && d.HasMember("utc") && d["utc"].IsUint() &&
                        Services::recoverRtc(d["utc"].GetUint(), cfg.rtcOffset);
        Serial.println(ok ? "[RTC] readback OK; awaiting tick" : "[RTC] recovery rejected or failed");
        return false; // Not a configuration write. Do not restart the device.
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
// Queue pointers only. Ownership moves on a successful send; the packet
// releases both allocations on every rejection, including backpressure.
bool receiveBle(BlePacket &packet) {
    if (!queue) return false;
    auto &d = *packet.doc;
    const auto &type = d["type"];
    Slot slot = Count;
    bool live = true, stale = false;
    const bool quota = type == "nivea.quota.snapshot";
    const bool mobileToday = type == "nivea.phone.calendar";
    const bool mobileGit = type == "nivea.phone.github";
    const bool mobileRange = type == "nivea.phone.range";
    const bool range = type == "nivea.calendar.range" || mobileRange;
    const bool calendar = type == "nivea.calendar.snapshot";
    const bool observation = type == "nivea.usage.observation";
    if (mobileToday) {
        if (!rangeCache || !d.HasMember("payload") || !d["payload"].IsObject() ||
            !d["payload"].HasMember("source") || d["payload"]["source"] != "phone" ||
            !d["payload"].HasMember("type") || d["payload"]["type"] != "calendar.today" ||
            !packet.unwrap(d["payload"], 65536)) return false;
        slot = Calendar;
    } else if (mobileGit) {
        if (packet.size > GitHubMaxBytes) return false;
        slot = GitHub;
    } else if (quota || range || calendar || observation) {
        if (!d.HasMember("payload") || !d["payload"].IsObject()) return false;
        auto &v = d["payload"];
        if (calendar) {
            CalendarSnapshot snapshot;
            return calendarMailbox && calendarSnapshotValue(v, snapshot) &&
                   xQueueOverwrite(calendarMailbox, &snapshot) == pdTRUE;
        }
        if (range) {
            if (!calendarRangeReply || !v.HasMember("first") || !v["first"].IsInt() ||
                !v.HasMember("day") || !v["day"].IsInt() ||
                !v.HasMember("offset") || !v["offset"].IsInt()) return false;
            CalendarRangeReply reply{};
            reply.generation = packet.generation;
            reply.phone = mobileRange;
            reply.key.first = v["first"].GetInt();
            reply.key.day = v["day"].GetInt();
            reply.key.offset = v["offset"].GetInt();
            if (!packet.unwrap(v, CalendarEvents::MaxBody)) return false;
            reply.parsed = packet.doc.get();
            if (xQueueSend(calendarRangeReply, &reply, 0) != pdTRUE) return false;
            packet.doc.release();
            return true;
        }
        if (quota) {
            if (!v.HasMember("status") || !v["status"].IsString() ||
                !(v["status"] == "live" || v["status"] == "cached" || v["status"] == "stale") ||
                !v.HasMember("snapshot") || !v["snapshot"].IsObject()) return false;
            auto &inner = v["snapshot"];
            live = v["status"] == "live";
            stale = v["status"] == "stale";
            if (!inner.HasMember("type") || inner["type"] != "codex.quota" ||
                !packet.unwrap(inner, 65536)) return false;
            slot = Quota;
        } else if (!packet.unwrap(v, UsageTodayMaxBody)) {
            return false;
        }
    } else {
        for (int i = 0; i < Count; ++i) {
            if (bridgeSlot(Slot(i)) && type == types[i]) { slot = Slot(i); break; }
        }
        if (slot == ComputerMusic && d.HasMember("source") && d["source"] == "phone") slot = PhoneMusic;
        if (slot == Count) return false;
    }
    Reply msg{slot, observation ? nullptr : packet.bytes.get(), int(packet.size),
              live, stale, 0, 200, packet.generation, mobileToday || mobileGit, packet.doc.get()};
    if (xQueueSend(queue, &msg, 0) != pdTRUE) return false;
    packet.doc.release();
    if (!observation) packet.bytes.release();
    const unsigned depth = uxQueueMessagesWaiting(queue);
    unsigned peak = queuePeak.load();
    while (depth > peak && !queuePeak.compare_exchange_weak(peak, depth)) {}
    if (!quota && !observation) link = Paired;
    return true;
}

// Called only after schema, business and slot validation, as on the HTTP path.
void bindFirstWeather(const V &packet) {
    if (weather.provider[0]) return;
    const auto &provider = packet["provider"];
    if (provider.GetStringLength() < sizeof weather.provider &&
        WeatherConfig::visibleLabel(provider.GetString(), provider.GetStringLength(), 64)) {
        memcpy(weather.provider, provider.GetString(), provider.GetStringLength() + 1);
        weather.follow = 1;
        receiver.configure(weather.provider, weather.place, cfg.calendar, true);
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
            if (calendarRangeReply) {
                rangeCache = new (memory) CalendarEvents::Cache{};
                ui.calendarEvents = rangeCache;
            } else {
                free(memory);
            }
        }
    }
    link = Joining;
    if (queue) {
        BleServer::begin(receiveBle);
        if (rangeCache) BleServer::setRequest(0, 0, -1);
    } else link = Failure;
}
void pollCalendar(ProductData &ui, const Navigation &nav, uint32_t now) {
    if (!rangeCache)
        return;
    static CalendarEvents::Request requested;
    static auto lastStatus = CalendarEvents::Status::Loading;
    static uint32_t lastExpiry = 0;
    const auto key = nav.page == Page::Calendar ?
        CalendarPage::request(nav.calendar, ui.rtc) : CalendarEvents::Request{};
    ui.calendarNow = now;
    // view() checks age on each lookup. Only prune old slots to prevent millis()
    // wraparound from reviving stale entries, including while Calendar is hidden.
    if (now - lastExpiry >= CalendarEvents::CacheAge) {
        rangeCache->expire(now);
        lastExpiry = now;
    }
    if (!(key == requested)) {
        requested = key;
        BleServer::setRequest(key.first, key.day, key.offset);
    }
    CalendarRangeReply reply{};
    if (xQueueReceive(calendarRangeReply, &reply, 0) == pdTRUE) {
        std::unique_ptr<Doc> parsed(reply.parsed);
        if (key.offset >= 0 && key == reply.key && reply.generation == BleServer::generation() &&
            reply.phone == phoneCalendar.active()) {
            CalendarEvents::Result result{};
            if (parsed && CalendarEvents::readRangeValue(*parsed, key, result))
                rangeCache->apply(result, now);
            else
                rangeCache->fault(key);
            changes.touch(Page::Calendar, now);
        }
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

uint32_t nextWaitMs(uint32_t now, Page visible) {
    if (Serial.available() > 0 || (queue && uxQueueMessagesWaiting(queue)) ||
        (calendarMailbox && !phoneCalendar.active() && uxQueueMessagesWaiting(calendarMailbox)) ||
        (calendarRangeReply && uxQueueMessagesWaiting(calendarRangeReply)))
        return 0;
    return Deadline::sooner(changes.visibleWaitMs(now, visible), BleServer::nextWaitMs(now));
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
    static uint32_t previousGeneration = 0;
    const auto generation = BleServer::generation();
    if (generation != previousGeneration || !bleConnected) {
        previousGeneration = generation;
        if (phoneGitHub.active() || mobileCalendar) {
            restoreDesktop(ui, now);
            changed = true;
        }
    }
    if (state != previous) {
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
    std::unique_ptr<Doc> parsed(received ? msg.parsed : nullptr);
    if (received) msg.parsed = nullptr; // Never retain a DOM pointer in the pending raw cache.
    if (received && (generation != msg.generation || (msg.phone && !bleConnected))) {
        free(msg.body);
        received = false;
    }
    if (received && msg.slot == Count) {
        usageObservation = !msg.online ? UsageObservation{} :
            parsed ? usageObservationValue(*parsed) : parseUsageObservation(msg.body, msg.size);
        free(msg.body);
        Serial.printf("[SYNC] id=%u observation=%s\n", msg.id,
                      usageObservation.tokens >= 0 ? "parsed" : "unavailable");
    } else if (received) {
        auto &e = receiver.entries[msg.slot];
        bool was = e.online;
        const auto previousNewsState = receiver.newsState;
        const auto previousNewsFault = receiver.newsFault;
        if (msg.body) {
            bool contentChanged = false, musicHeartbeat = false;
            const char *result;
            if (msg.phone) {
                auto &overlay = msg.slot == Calendar ? phoneCalendar : phoneGitHub;
                const bool first = !overlay.active();
                if (msg.slot == Calendar && !mobileCalendar) {
                    auto *memory = heap_caps_malloc(sizeof(MobileCalendar), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (memory) mobileCalendar = new (memory) MobileCalendar{};
                }
                result = msg.slot == Calendar && !mobileCalendar ? "MEMORY" :
                    overlay.put(receiver, msg.slot, msg.body, msg.size, utc(ui.rtc), contentChanged,
                                std::move(parsed));
                if (first && overlay.active()) {
                    if (msg.slot == Calendar) {
                        mobileCalendar->desktop = rangeCache;
                        mobileCalendar->snapshot = view.calendarSnapshot;
                        view.calendarSnapshot.reason = CalendarReason::None;
                        view.calendarSnapshot.at = view.calendarSnapshot.nextStart = UnknownTime;
                        rangeCache = &mobileCalendar->cache;
                        ui.calendarEvents = rangeCache;
                        changes.touch(Page::Calendar, now);
                    } else {
                        desktopCache = ui.githubCache;
                        ui.githubCache = "Phone / RAM";
                    }
                }
            } else if ((msg.slot == Calendar && phoneCalendar.active()) ||
                       (msg.slot == GitHub && phoneGitHub.active())) {
                result = "SOURCE";
            } else result =
                receiver.accept(msg.body, msg.size, msg.slot, Origin::Bridge, utc(ui.rtc),
                                msg.online && state != Failure && state != Denied &&
                                    state != Offline && state != Joining,
                                msg.stale, &contentChanged, std::move(parsed), bindFirstWeather,
                                &musicHeartbeat);
            Serial.printf("[SYNC] id=%u receiver=%s\n", msg.id, result);
            if (!strcmp(result, "OK")) {
                changed = true;
                if (contentChanged) {
                    changes.touch(msg.slot, now, musicHeartbeat);
                    if (!msg.phone && cacheAllowed(msg.slot, fsReady, msg.size)) {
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
                if (phoneGitHub.active()) desktopCache = label;
                else if (strcmp(ui.githubCache, label)) {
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
    // The mailbox holds the latest value. A failed receive leaves the current
    // snapshot intact and avoids zeroing a 1 KiB stack object on every poll.
    if (calendarMailbox && !phoneCalendar.active() && xQueueReceive(calendarMailbox, &view.calendarSnapshot, 0) == pdTRUE) {
        changed = true;
        changes.touch(Calendar, now);
    }
    // Quality, date rollover and countdown depend on the RTC snapshot already
    // sampled by loopTask. Packets, link changes and replies bypass the guard.
    static int64_t lastResetClock = UnknownTime;
    static RtcReading projected;
    const auto &rtc = ui.rtc;
    if (!received && !changed && rtc.valid == projected.valid &&
        rtc.year == projected.year && rtc.month == projected.month && rtc.day == projected.day &&
        rtc.hour == projected.hour && rtc.minute == projected.minute && rtc.second == projected.second)
        return;
    projected = rtc;
    const auto stamp = utc(rtc);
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
uint32_t visibleBatchWaitMs(uint32_t now, Page page) { return changes.visibleWaitMs(now, page); }
bool pendingPageChanges(Page page) { return changes.pending(page); }
void pagePresented(Page page) { changes.presented(page); }
} // namespace BridgeClient
