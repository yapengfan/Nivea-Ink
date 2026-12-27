#include "receiver.h"
#include "weather_config.h"
#include "calendar_config_tests.h"
#include "typography_samples.h"
#include "bridge_delivery.h"
#include <deque>
#include "http_tests.h"
#include "bridge_poll.h"
#include "cache_record.h"
#include "cache_tests.h"
#include "cache_mount_tests.h"
#include <chrono>
#include "sync_view.h"
#include "next_reset_tests.h"
#include "sync_refresh.h"
#include <cassert>
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstring>
using namespace Sync;
namespace {
std::string read(const std::string &filename) {
    std::ifstream f(filename, std::ios::binary);
    assert(f.good());
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
std::string replace(std::string s, const char *a, const char *b) {
    auto i = s.find(a);
    assert(i != s.npos);
    s.replace(i, strlen(a), b);
    return s;
}
void expect(const char *value, const char *expected) {
    if (strcmp(value, expected)) {
        std::cerr << "expected " << expected << " received " << value << "\n";
        std::exit(1);
    }
}
void passed(int i) { std::cout << "R" << (i < 10 ? "0" : "") << i << " PASS\n"; }
void refreshCoalescingTests() {
    using Sync::PageChanges;
    auto bit = [](Page page) { return 1u << int(page); };
    PageChanges burst;
    burst.touch(Quota, 100);
    burst.touch(Feed, 500);
    burst.touch(Page::Calendar, 800);
    assert(!burst.release(1649));
    assert(burst.release(1650) == (bit(Page::Overview) | bit(Page::Feed) | bit(Page::Calendar)));
    assert(!burst.release(2000) && burst.pending(Page::Overview));
    burst.touch(Quota, 2001); // New projection behind the physical gate joins the owed frame.
    assert(!burst.release(2851) && burst.pending(Page::Overview));
    burst.presented(Page::Overview);
    assert(!burst.pending(Page::Overview) && burst.pending(Page::Feed));
    burst.touch(Quota, 2900);
    assert(burst.release(3750) == bit(Page::Overview));

    PageChanges stream;
    const uint32_t start = UINT32_MAX - 999;
    stream.touch(News, start);
    for (uint32_t offset = 500; offset < 5000; offset += 500) {
        stream.touch(GitHub, start + offset);
        assert(!stream.release(start + offset));
    }
    stream.touch(Calendar, start + 5000);
    assert(stream.release(start + 5000) == (bit(Page::News) | bit(Page::GitHub) | bit(Page::Today)));
    assert(!stream.release(start + 5001) && stream.pending(Page::News));

    PageChanges consumed;
    consumed.touch(Quota, 100);
    consumed.touch(Weather, 300);
    consumed.presented(Page::Overview);
    assert(consumed.release(1150) == bit(Page::Today));
    assert(!consumed.pending(Page::Overview) && consumed.pending(Page::Today));
    std::cout << "PASS refresh quiet window, maximum deferral, timer wrap and pending until presentation\n";
}
void musicHeartbeatTests() {
    Receiver receiver;
    ProductData ui;
    Projection projection;
    const auto song = read("examples/music.current.json");
    const auto epoch = timestampMs("2026-11-28T15:00:00+08:00");
    auto push = [&](Slot slot, const char *time, int elapsed, bool heartbeat, bool online = true,
                    const char *title = "golden hour") {
        auto wire = replace(replace(song, "15:00:00", time), "golden hour", title);
        if (slot == PhoneMusic) wire = replace(wire, "computer", "phone");
        bool changed = false, stampOnly = !heartbeat;
        const auto now = epoch + elapsed * 1000LL;
        expect(receiver.accept(wire.data(), wire.size(), slot, Origin::Bridge, now,
                               online, false, &changed, nullptr, nullptr, &stampOnly), "OK");
        assert(changed && stampOnly == heartbeat && receiver.entries[slot].at == now);
        PageChanges pages;
        pages.touch(slot, 0, stampOnly);
        assert(pages.pending(Page::Music) && pages.pending(Page::Overview) == !heartbeat);
        assert(pages.pending(Page::Connections) == (slot == PhoneMusic && !heartbeat));
        projection.update(ui, receiver, now, false);
        assert(receiver.music(now) == slot);
        assert(std::string(ui.music.title.data, ui.music.title.size) == title);
    };
    push(ComputerMusic, "15:00:00", 0, false);
    push(ComputerMusic, "15:00:35", 35, true);
    push(ComputerMusic, "15:01:05", 65, true);
    assert(!ui.notices.music && strstr(projection.music, "15:01") && strstr(projection.overview, "Music live"));
    push(PhoneMusic, "15:01:06", 66, false);
    push(PhoneMusic, "15:01:09", 69, true);
    push(ComputerMusic, "15:01:10", 70, false); // Same content but newest source changes.
    push(ComputerMusic, "15:01:11", 71, false, true, "new title");
    push(ComputerMusic, "15:02:12", 132, false, true, "new title"); // TTL crossed.
    push(ComputerMusic, "15:02:13", 133, false, false, "new title");
    assert(strstr(projection.overview, "Music cache"));
    assert(ui.notices.music && !strcmp(ui.notices.music, u8"缓存"));
    push(ComputerMusic, "15:02:14", 134, false, true, "new title");
    assert(!ui.notices.music && strstr(projection.overview, "Music live"));
    projection.update(ui, receiver, epoch + 200000, false);
    assert(ui.notices.music && !strcmp(ui.notices.music, u8"已过期"));
    std::cout << "PASS music heartbeat, details stamp, source tie-break, track, TTL and quality changes\n";
}
void quotaBatchTests() {
    Receiver receiver;
    ProductData ui;
    Projection view;
    PageChanges changes;
    const std::string initial = read("examples/codex.quota.json");
    const auto now = timestampMs("2026-11-28T15:02:00+08:00");
    uint32_t mono = 100;
    auto accept = [&](const std::string &packet, const char *expected) {
        bool changed = false;
        expect(receiver.accept(packet.data(), packet.size(), Quota, Origin::Bridge, now, true,
                               false, &changed), expected);
        if (changed)
            changes.touch(Quota, mono);
    };
    accept(initial, "OK");
    assert(view.update(ui, receiver, now, false));
    assert(!ui.revision[int(Page::Overview)] && ui.nextReset.remainingMinutes == 178);
    assert(changes.release(950) == (1u << int(Page::Overview)));
    changes.presented(Page::Overview);
    accept(initial, "DUPLICATE");
    assert(changes.release(1000) == 0);
    mono = 1100;
    auto refreshed = replace(initial, "15:00:00", "15:01:00");
    accept(refreshed, "OK");
    auto reset = replace(replace(refreshed, "15:01:00", "15:02:00"), "18:00:00", "18:01:00");
    accept(reset, "OK");
    changes.touch(Weather, 1300);
    assert(view.update(ui, receiver, now, false));
    assert(ui.nextReset.remainingMinutes == 179 && ui.usage.fiveHour == 74);
    assert(!strcmp(ui.quotaStamp, "11-28 15:02") && !ui.revision[int(Page::Overview)]);
    assert(!changes.release(2149));
    assert(changes.release(2150) == ((1u << int(Page::Overview)) | (1u << int(Page::Today))));
    assert(view.updateReset(ui, receiver, now + 60000, false));
    assert(!ui.revision[int(Page::Overview)] && ui.nextReset.remainingMinutes == 178);
    auto invalid = replace(reset, "\"remainingPercent\": 74", "\"remainingPercent\": 110");
    bool invalidChanged = true;
    assert(strcmp(receiver.accept(invalid.data(), invalid.size(), Quota, Origin::Bridge,
                                  now, true, false, &invalidChanged), "OK"));
    assert(!invalidChanged);
    auto missing = replace(reset, "\"remainingPercent\": 74,", "");
    assert(strcmp(receiver.accept(missing.data(), missing.size(), Quota, Origin::Bridge,
                                  now, true, false, &invalidChanged), "OK"));
    assert(!invalidChanged);
    std::cout << "PASS Quota packets, duplicate, refreshed stamp, merged reset and Weather, invalid and missing fields\n";
}
void weatherPolicyTests() {
    using namespace WeatherConfig;
    struct MemoryNvs {
        Record saved{};
        unsigned writes = 0;
        bool fail = false;
        size_t getBytesLength(const char *key) { assert(!strcmp(key,"weather1")); return writes ? sizeof saved : 0; }
        size_t getBytes(const char *key, void *out, size_t n) {
            assert(!strcmp(key,"weather1") && n == sizeof saved); memcpy(out,&saved,n); return n;
        }
        size_t putBytes(const char *key, const void *in, size_t n) {
            assert(!strcmp(key,"weather1") && n == sizeof saved);
            if (fail) return 0;
            memcpy(&saved,in,n); ++writes; return n;
        }
    } store;
    Record active;
    load(store,7,"","",active);
    assert(!active.follow && !active.provider[0] && !active.revision);
    auto set = [&](const char *json, uint32_t generation=7) {
        rapidjson::Document d; d.Parse(json);
        return save(store,d,active,generation,"","");
    };
    const char *follow = R"({"command":"weather.set","mode":"follow_bridge","provider":"demo"})";
    assert(set(follow,0)==Change::Invalid && !store.writes);
    assert(set(follow)==Change::Save && store.writes==1);
    load(store,7,"","",active);
    assert(active.follow && active.revision==1 && set(follow)==Change::Same && store.writes==1);
    assert(set(R"({"command":"weather.set","mode":"follow_bridge","provider":"　"})")==Change::Invalid);
    store.fail=true;
    assert(set(R"({"command":"weather.set","mode":"fixed"})")==Change::Invalid);
    load(store,7,"","",active);
    assert(active.follow && active.revision==1);
    store.fail=false;
    assert(set(R"({"command":"weather.set","mode":"fixed","provider":"demo","place":"City A"})")==Change::Save);
    load(store,7,"","",active);
    assert(!active.follow && active.revision==2 && !strcmp(active.place,"City A"));
    load(store,9,"legacy","old",active);
    assert(!active.follow && !active.revision && !strcmp(active.provider,"legacy") && !strcmp(active.place,"old"));

    auto a = replace(read("examples/weather.current.json"), u8"示例地点","City A");
    auto same = replace(a,"City A","City B");
    auto b = replace(replace(same,"15:00:00","15:01:00"),"18.4","19.4");
    auto now = timestampMs("2026-11-28T15:01:00+08:00");
    Receiver live;
    auto accept = [&](const std::string &p) {
        return live.accept(p.data(),p.size(),Weather,Origin::Bridge,now,true);
    };
    live.configure("demo","City A","");
    expect(accept(a),"OK"); expect(accept(b),"SOURCE");
    live.configure("demo","","",true);
    assert(live.selected(Weather));
    expect(accept(a),"OK"); expect(accept(same),"CONFLICT");
    expect(accept(replace(b,"demo","other")),"SOURCE");
    assert(strcmp(accept(replace(b,"City B",u8"　")),"OK"));
    expect(live.accept(b.data(),b.size(),Weather,Origin::Local,now,true),"SOURCE");
    expect(live.accept(b.data(),b.size(),Weather,Origin::Bridge,now+3600000,true),"EXPIRED_WEATHER");
    expect(accept(b),"OK"); expect(accept(a),"OLD_PACKET");
    Projection view; ProductData ui;
    view.update(ui,live,now);
    assert(std::string(ui.weatherPlace.data,ui.weatherPlace.size)=="City B" && strstr(ui.weather,"19.4"));
    for(bool compressed : {false,true}) {
        std::string path=std::string(std::getenv("NIVEA_CACHE_TEST_DIR"))+"/weather-fixture.bin";
        CacheTests::save(path,a,compressed,1);
        Receiver reboot;
        reboot.configure("demo","","",true);
        assert(!CacheTests::load(path,compressed,reboot,7,now,Weather,2));
        assert(!CacheTests::load(path,compressed,reboot,9,now,Weather,1));
        assert(CacheTests::load(path,compressed,reboot,7,now,Weather,1));
        view.update(ui,reboot,now);
        assert(std::string(ui.weatherPlace.data,ui.weatherPlace.size)=="City A" && strstr(ui.weather,"18.4"));
        assert(reboot.quality(Weather,now)==Quality::Cached && strstr(ui.footer[int(Page::Today)],"cache"));
        assert(ui.weatherStamp && strstr(ui.weatherStamp, u8"缓存"));
        CacheTests::save(path,b,compressed,1);
        assert(CacheTests::load(path,compressed,reboot,7,now,Weather,1));
        view.update(ui,reboot,now);
        assert(std::string(ui.weatherPlace.data,ui.weatherPlace.size)=="City B");
    }
    std::puts("W1 PASS: migration, settings persistence/idempotence/failure, policy, freshness, city projection and scoped raw/DEFLATE recovery.");
}
void saturatedProjection() {
    const auto now = timestampMs("2026-11-28T15:00:00+08:00");
    auto quota = read("examples/codex.quota.json");
    auto music = replace(read("examples/music.current.json"), "golden hour", u8"Track 星 A");
    auto feed = replace(read("examples/codex.feed.json"), u8"\"taskTitle\": \"Nivea Ink 数据协议\"",
                        u8"\"taskTitle\": \"Build 中文 42\"");
    std::string title = "09:00 ";
    for (int i = 0; i < 180; ++i) title += u8"会";
    auto calendar = replace(read("examples/calendar.today.json"), u8"示例全天事项", title.c_str());
    struct Item { Slot slot; std::string body; const char *expected; };
    const Item replies[] = {
        {Quota, quota, "OK"}, {Feed, feed, "OK"}, {ComputerMusic, music, "OK"},
        {Quota, quota, "DUPLICATE"}, {Quota, replace(quota, "15:00:00", "14:59:00"), "OLD_PACKET"},
        {Weather, "{}", "VERSION"}, {Calendar, calendar, "OK"}
    };
    Receiver receiver;
    receiver.configure("demo", "demo", "phone");
    ProductData ui;
    Projection view;
    std::deque<unsigned> fifo;
    unsigned next = 0, stalls = 0;
    auto consume = [&] {
        const unsigned id = fifo.front();
        fifo.pop_front();
        assert(next++ == id);
        auto &item = replies[id];
        auto *old = receiver.entries[item.slot].packet.get();
        auto result = receiver.accept(item.body.data(), item.body.size(), item.slot,
                                      Origin::Bridge, now + 61000, true);
        expect(result, item.expected);
        if (strcmp(result, "OK")) assert(receiver.entries[item.slot].packet.get() == old);
        view.update(ui, receiver, now + 61000);
        std::cout << "synthetic id=" << id << " receiver=" << result << " projection=checked\n";
    };
    for (unsigned id = 0; id < sizeof(replies)/sizeof(replies[0]); ++id) {
        int ticks = 0;
        BridgeClient::deliver([&] {
            if (fifo.size() == 3 && ++ticks == 12) consume();
            if (fifo.size() == 3) return false;
            fifo.push_back(id);
            return true;
        }, [&] { ++stalls; });
    }
    while (!fifo.empty()) consume();
    assert(next == 7 && stalls == 4 && ui.usage.fiveHour == 74);
    assert(receiver.quality(ComputerMusic, now + 61000) == Quality::Stale);
    assert(std::string(ui.music.title.data, ui.music.title.size) == u8"Track 星 A" &&
           std::string(ui.messages[0].task.data, ui.messages[0].task.size) == u8"Build 中文 42");
    assert(ui.eventCount == 3 && ui.events[0].minute == -1 && ui.events[1].minute == 9 * 60);
    assert(title == std::string(ui.events[0].title.data, ui.events[0].title.size));
}
void typographyProjection() {
    using namespace TypographySamples;
    const auto now = timestampMs("2026-11-28T15:00:00+08:00");
    Receiver receiver;
    receiver.configure("demo", City, "phone");
    ProductData ui;
    Projection projection;
    auto accept = [&](const std::string &packet, Slot slot, const char *expected = "OK") {
        expect(receiver.accept(packet.data(), packet.size(), slot, Origin::Bridge, now, true), expected);
    };
    accept(replace(read("examples/weather.current.json"), u8"示例地点", City), Weather);
    auto music = replace(read("examples/music.current.json"), "golden hour", u8"上海 XYZ\\u0000保留尾部");
    accept(music, ComputerMusic);
    const auto feed = replace(read("examples/codex.feed.json"), u8"正在校验统一数据结构。", Summary);
    accept(feed, Feed);
    projection.update(ui, receiver, now);
    assert(std::string(ui.weatherPlace.data, ui.weatherPlace.size) == City);
    const char title[] = u8"上海 XYZ\0保留尾部";
    assert(ui.music.title.size == sizeof(title) - 1);
    assert(memcmp(ui.music.title.data, title, ui.music.title.size) == 0);
    assert(std::string(ui.messages[0].summary.data, ui.messages[0].summary.size) == Summary);
    assert(ui.messages[0].occurredAt.size > 16 && ui.currentTask);
    std::string overlong(257, 'A');
    accept(replace(feed, Summary, overlong.c_str()), Feed, "SCHEMA");
    assert(receiver.entries[Feed].packet);
    std::cout << "PASS UTF-8 source projection, embedded NUL preservation, source timestamp and overlength protection\n";
}
void manifest() {
    auto raw = read("tests/manifest.json");
    rapidjson::Document m;
    m.Parse(raw.c_str());
    int count = 0;
    auto test = [&](const char *file, const char *expected) {
        auto bytes = read(file);
        Doc d;
        Slot slot;
        auto result = validate(bytes.data(), bytes.size(), d, slot);
        if (strcmp(expected, result))
            std::cerr << file << " ";
        expect(result, expected);
        ++count;
    };
    for (auto &n : m["valid"].GetArray())
        test(n.GetString(), "OK");
    for (auto &v : m["invalid"].GetArray())
        test(v["file"].GetString(), v["expected"].GetString());
    std::cout << "Schema and semantic fixtures: " << count << " PASS\n";
}
int todayWire(const char *metadataFile, const char *scenario) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    HttpTests::Socket metaSocket{read(metadataFile)};
    HttpTests::Reply metaReply;
    assert(HttpTests::read(metaSocket, metaReply, CalendarSnapshotMaxBytes, true) == 200);
    Projection projection;
    assert(readCalendarSnapshot(metaReply.body, metaReply.size, projection.calendarSnapshot));
    Receiver receiver;
    receiver.configure("", "", "computer");
    std::ostringstream wire;
    wire << std::cin.rdbuf();
    HttpTests::Socket todaySocket{wire.str()};
    HttpTests::Reply todayReply;
    const auto code = HttpTests::read(todaySocket, todayReply);
    if (code == 200)
        expect(receiver.accept(todayReply.body, todayReply.size, Calendar, Origin::Bridge,
                               now, todayReply.online, todayReply.stale), "OK");
    else
        assert(code == 503);
    ProductData ui;
    projection.update(ui, receiver, now);
    const std::string state(scenario);
    if (state == "unconfigured")
        assert(code == 503 && !strcmp(ui.agenda, u8"日历来源未配置") && !ui.nextAgenda);
    else if (state == "error")
        assert(code == 503 && !strcmp(ui.agenda, u8"日历读取失败") && !ui.nextAgenda);
    else if (state == "empty")
        assert(code == 200 && !strcmp(ui.agenda, u8"暂无日程") && !ui.nextAgenda);
    else {
        assert(code == 200 && ui.eventCount == 1 && ui.events[0].minute == -1);
        assert(std::string(ui.nextAgenda.data, ui.nextAgenda.size) == "Tomorrow timed");
        assert(ui.nextAgendaAt > now && ui.nextAgendaTime);
        assert(state == "cached" ? !strcmp(ui.agendaNotice, u8"读取失败") : !ui.agendaNotice);
        projection.calendarSnapshot.at -= 1;
        projection.updateUpcoming(ui, receiver, now);
        assert(!ui.nextAgenda); // A different observation cannot borrow this preview.
    }
    std::cout << "PASS C1 HTTP " << scenario << "\n";
    return 0;
}
void newsTests() {
    const auto at = timestampMs("2026-12-03T16:00:00Z");
    auto packet = [](const std::string &state, const std::string &items, bool cached = false) {
        return R"({"type":"news.rss","schemaVersion":1,"updatedAt":"2026-12-03T15:00:00Z","state":")"
             + state + R"(","usingCache":)" + (cached ? "true" : "false") + R"(,"items":[)" + items + "]}";
    };
    std::ostringstream rows;
    for (int i = 0; i < 20; ++i) {
        if (i) rows << ',';
        rows << R"({"id":")" << i << R"(","title":"Article )" << i
             << R"(","source":"Publisher","category":"Science","summary":"Short abstract","url":"https://example.invalid/story","publishedAt":"2026-12-03T14:00:00Z"})";
    }
    const auto full = packet("ready", rows.str());
    auto maxWire = full;
    maxWire.resize(NewsMaxBytes, ' ');
    Receiver rx;
    bool changed = false;
    auto accept = [&](const std::string &raw) {
        return rx.accept(raw.data(), raw.size(), News, Origin::Bridge, at, true, false, &changed);
    };
    expect(accept(maxWire), "OK");
    assert(changed);
    Projection model;
    ProductData ui;
    model.update(ui, rx, at);
    assert(ui.news.count == 20 && !ui.news.cached && !ui.news.status);
    assert(!strcmp(ui.news.rows[19].title.data, "Article 19"));
    assert(!strcmp(ui.news.rows[0].source.data, "Publisher") && !strcmp(ui.news.rows[0].category.data, "Science"));
    assert(!strcmp(ui.news.rows[0].summary.data, "Short abstract") && ui.news.rows[0].publishedAt);
    assert(!strcmp(ui.news.rows[0].url.data, "https://example.invalid/story"));
    expect(accept(maxWire + ' '), "SIZE");
    expect(accept(packet("ready",rows.str()+R"(,{"id":"21","title":"Extra"})")), "SCHEMA");
    expect(accept("{not JSON"), "JSON");
    assert(rx.entries[News].packet);
    const auto observed = rx.entries[News].at;
    const auto checked = replace(full, R"("usingCache")", R"("checkedAt":"2026-12-03T15:59:00Z","usingCache")");
    expect(accept(checked), "OK");
    assert(!changed && rx.entries[News].at == observed);
    expect(accept(packet("failed", "")), "OK");
    model.update(ui, rx, at);
    assert(!changed && ui.news.cached && ui.news.count == 20 && rx.entries[News].at == observed);
    assert(!strcmp(ui.news.updatedAt, "12-03 23:00"));

    rx.setNewsFault(newsHttpFault(503, true));
    model.update(ui, rx, at);
    assert(ui.news.cached && !strcmp(ui.news.status, u8"Bridge 不可用"));
    rx.setNewsFault(newsHttpFault(-1, false));
    model.update(ui, rx, at);
    assert(ui.news.cached && !strcmp(ui.news.status, u8"网络连接失败"));
    assert(newsHttpFault(404, true) == NewsFault::Unsupported);
    expect(accept(packet("partial_failure", R"({"id":"a","title":"Visible","category":false,"url":"javascript:x"},{"id":"broken"},{"id":"b","title":"Second","publishedAt":null})",true)), "OK");
    model.update(ui, rx, at);
    assert(ui.news.count == 2 && ui.news.cached && !ui.news.rows[0].url && !ui.news.rows[0].category);
    assert(!ui.news.rows[1].publishedAt);
    expect(accept(packet("ready", R"({"id":"bad"})")), "NEWS_ITEMS");
    assert(rx.entries[News].packet && (*rx.entries[News].packet)["items"].Size() == 2);

    using namespace BridgeClient;
    const CacheHeader record{7, uint32_t(full.size()), 0x1234};
    Receiver reboot;
    assert(cacheAllowed(News, true, NewsMaxBytes) && !cacheAllowed(News, false, 1));
    assert(!restorePacket(reboot, News, 6, record, full.data(), full.size(), record.crc, at));
    assert(!restorePacket(reboot, News, 7, record, full.data(), full.size(), record.crc + 1, at));
    assert(restorePacket(reboot, News, 7, record, full.data(), full.size(), record.crc, at));
    assert(restorePacket(reboot, News, 7, record, full.data(), full.size(), record.crc, at) == false);
    model.update(ui, reboot, at);
    assert(ui.news.count == 20 && ui.news.cached && !strcmp(ui.news.updatedAt, "12-03 23:00"));
    expect(accept(packet("empty","")), "OK");
    model.update(ui, rx, at);
    assert(ui.news.count == 0 && !ui.news.cached && !strcmp(ui.news.status, u8"暂无新闻"));
    PageChanges changes;
    changes.touch(News, 0);
    assert(changes.release(5000) == (1u << int(Page::News)));
    std::puts("PASS NEWS size, order, optional fields, HTTP faults, cache identity and recovery");
}

int newsWire(const char *output, const char *freshness = nullptr) {
    std::ostringstream in;
    in << std::cin.rdbuf();
    HttpTests::Socket socket{in.str()};
    HttpTests::Reply reply;
    assert(HttpTests::read(socket, reply, NewsMaxBytes, true) == 200);
    Receiver receiver;
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    expect(receiver.accept(reply.body, reply.size, News, Origin::Bridge, now, reply.online), "OK");
    ProductData ui;
    Projection projection;
    projection.update(ui, receiver, now);
    assert(ui.news.count > 0 && ui.news.rows[0].title && ui.news.rows[0].url && ui.news.updatedAt);
    if (freshness) {
        assert(ui.news.cached == (strcmp(freshness, "live") != 0));
        assert(reply.stale == (strcmp(freshness, "stale") == 0));
        if (!strcmp(freshness, "partial"))
            assert(receiver.newsState == NewsState::Partial);
    }
    std::ofstream payload(output, std::ios::binary);
    payload.write(reply.body, reply.size);
    assert(payload.good());
    std::cout << "PASS NEWS Bearer HTTP body and firmware projection, count=" << ui.news.count;
    if (freshness)
        std::cout << " fixture=" << freshness;
    std::cout << "\n";
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--quota-batch")) {
        refreshCoalescingTests();
        musicHeartbeatTests();
        quotaBatchTests();
        ResetTests::run();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--news-check")) {
        newsTests();
        return 0;
    }
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "--news-http"))
        return newsWire(argv[2], argc == 4 ? argv[3] : nullptr);
    if (argc == 4 && !strcmp(argv[1], "--today-wire"))
        return todayWire(argv[2], argv[3]);
    if (argc == 2 && !strcmp(argv[1], "--stdin")) {
        std::ostringstream bytes;
        bytes << std::cin.rdbuf();
        auto raw = bytes.str();
        Doc d;
        Slot s;
        const char *code = validate(raw.data(), raw.size(), d, s);
        std::cout << code << "\n";
        return strcmp(code, "OK") != 0;
    }
    const bool liveReset = argc == 3 && !strcmp(argv[1], "--live-reset");
    bool realtime = liveReset || (argc == 3 && !strcmp(argv[1], "--live-http"));
    if (argc == 3 && (realtime || !strcmp(argv[1], "--http"))) {
        std::ostringstream bytes;
        bytes << std::cin.rdbuf();
        HttpTests::Socket socket{bytes.str()};
        HttpTests::Reply reply;
        int status = HttpTests::read(socket, reply);
        if (status != 200) {
            std::cout << "HTTP " << status << "\n";
            return 1;
        }
        if (!strcmp(argv[2], "health")) {
            bool ok = BridgeClient::healthy(reply.body, reply.size);
            std::cout << (ok ? "OK" : "HEALTH") << "\n";
            return !ok;
        }
        Receiver receiver;
        receiver.configure("test-provider", "test-place", "phone");
        const int64_t wall = realtime ? std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count() : UnknownTime;
        const char *result =
            receiver.accept(reply.body, reply.size, Slot(atoi(argv[2])), Origin::Bridge,
                            wall, reply.online, reply.stale);
        if (!strcmp(result, "OK")) {
            auto slot = Slot(atoi(argv[2]));
            Projection projected;
            ProductData ui;
            projected.update(ui, receiver, realtime ? wall : receiver.entries[slot].at);
            if (realtime) {
                Quality expected = reply.stale ? Quality::Stale : reply.online ? Quality::Live : Quality::Cached;
                if (receiver.quality(slot, wall) != expected) return 1;
            }
            auto &data = (*receiver.entries[slot].packet)["data"];
            bool visible = false;
            switch (slot) {
            case Quota:
                visible = ui.quotaStamp != nullptr;
                if (liveReset) {
                    const auto &reset = data[ui.nextReset.weeklyOnly ? "weekly" : "fiveHour"]["resetAt"];
                    if (!reset.IsString()) return 1;
                    const auto target = timestampMs(reset.GetString());
                    char local[16], expected[8];
                    beijingTimeMs(target, local);
                    std::snprintf(expected, sizeof expected, "%02d:%02d",
                                  ui.nextReset.localMinute / 60, ui.nextReset.localMinute % 60);
                    visible &= target > wall && !ui.nextReset.cached && !strcmp(local + 6, expected) &&
                               ui.nextReset.remainingMinutes == (target - wall + 59999) / 60000;
                }
                break;
            case Sync::Usage:
                visible = ui.usage.lifetime == int64_t(data["accountTotal"].GetDouble());
                if (realtime && receiver.currentDay(slot, wall)) {
                    visible &= ui.usage.today == (data["today"].IsNull() ? -1 : data["today"].GetInt64());
                    visible &= ui.usage.yesterday == data["yesterday"].GetInt64();
                    visible &= ui.usage.sevenDays == data["last7Days"].GetInt64();
                    for (unsigned i = 0; i < 7; ++i)
                        visible &= ui.usage.daily[i].tokens == data["dailyLast7Days"][i]["tokens"].GetInt64();
                }
                break;
            case Feed:
                visible = ui.messageCount == int(data["messages"].Size());
                break;
            case ComputerMusic:
            case PhoneMusic:
                visible = ui.music.playback && data["playbackState"] == ui.music.playback;
                break;
            case Weather:
                visible = ui.weather == projected.weather;
                break;
            case GitHub:
                visible = ui.github.count == int(data["repositories"].Size()) &&
                          !strcmp(ui.github.state, data["state"].GetString()) &&
                          bool(ui.github.account) == !data["account"].IsNull();
                if (ui.github.count)
                    visible &= ui.github.rows[0].id.size == data["repositories"][0]["id"].GetStringLength();
                break;
            case Calendar:
                visible = ui.events || ui.agenda;
                break;
            default:
                break;
            }
            if (!visible)
                return 1;
        }
        std::cout << result << "\n";
        return strcmp(result, "OK") != 0;
    }
    // One producer, a three-entry FIFO, consumer stalled beyond the old two-second timeout.
    std::deque<int> fifo;
    std::vector<int> consumed;
    int blocked = 0;
    for (int id = 0; id < 12; ++id) {
        int waits = 0;
        BridgeClient::deliver([&] {
            if (fifo.size() == 3 && ++waits >= 12) {
                consumed.push_back(fifo.front());
                fifo.pop_front();
            }
            if (fifo.size() == 3) return false;
            fifo.push_back(id);
            return true;
        }, [&] { ++blocked; });
    }
    consumed.insert(consumed.end(), fifo.begin(), fifo.end());
    assert(blocked == 9 && consumed.size() == 12);
    for (int id = 0; id < 12; ++id) assert(consumed[id] == id);
    std::cout << "PASS saturated FIFO, delayed consumer, exactly-once ordered delivery\n";
    saturatedProjection();
    typographyProjection();
    HttpTests::run();
    std::cout << "HTTP deadline, retry, limits, framing and authentication checks PASS\n";
    Sync::PageChanges changes;
    changes.touch(Quota, 0);
    changes.touch(Feed, 100);
    changes.touch(Feed, 150);
    assert(changes.release(999) == 0);
    assert(changes.release(1000) == ((1u << int(Page::Overview)) | (1u << int(Page::Feed))));
    assert(changes.release(60000) == 0);
    changes.presented(Page::Overview);
    changes.touch(Weather, 60000);
    assert(changes.release(60850) == (1u << int(Page::Today)));
    changes.touch(PhoneMusic, 61000);
    assert(changes.release(61850) == ((1u << int(Page::Overview)) | (1u << int(Page::Music)) |
                                    (1u << int(Page::Connections))));
    manifest();
    calendarConfigTests();
    newsTests();
    refreshCoalescingTests();
    musicHeartbeatTests();
    quotaBatchTests();
    weatherPolicyTests();
    ResetTests::run();
    auto quota = read("examples/codex.quota.json"), usage = read("examples/codex.usage.json");
    auto music = read("examples/music.current.json"),
         weather = read("examples/weather.current.json");
    auto cal = read("examples/calendar.empty.json");
    auto at = timestampMs("2026-11-28T15:00:00+08:00");
    Receiver r;
    Projection view;
    ProductData ui;
    auto put = [&](const std::string &p, Slot s, const char *expected) {
        expect(r.accept(p.data(), p.size(), s, Origin::Bridge, at + 60000, true), expected);
    };
    put(quota, Quota, "OK");
    view.update(ui, r, at + 60000);
    assert(ui.usage.fiveHour == 74 && r.quality(Quota, at + 60000) == Quality::Live);
    passed(1);
    put(replace(quota, "15:00:00", "14:59:00"), Quota, "OLD_PACKET");
    assert(r.entries[Quota].at == at);
    passed(2);
    put(quota, Quota, "DUPLICATE");
    assert(r.entries[Quota].at == at);
    passed(3);
    put(replace(quota, "42", "40"), Quota, "CONFLICT");
    assert((*r.entries[Quota].packet)["data"]["weekly"]["remainingPercent"] == 42);
    passed(4);
    put(usage, Sync::Usage, "OK");
    auto previous = r.entries[Sync::Usage].packet.get();
    put(read("tests/invalid/tokens-total-mismatch.json"), Sync::Usage, "USAGE_TOTAL");
    assert(previous == r.entries[Sync::Usage].packet.get());
    passed(5);
    r.entries[Quota].online = false;
    view.update(ui, r, at + 60000);
    assert(strstr(view.overview, "Quota cache") && ui.usage.fiveHour == 74);
    passed(6);
    put(quota, Quota, "DUPLICATE");
    assert(r.quality(Quota, at + 600000) == Quality::Stale);
    passed(7);
    Receiver untrusted;
    expect(untrusted.accept(quota.data(), quota.size(), Quota, Origin::Bridge, UnknownTime, true),
           "OK");
    assert(untrusted.quality(Quota, UnknownTime) == Quality::Cached &&
           untrusted.quality(Quota, at) == Quality::Live);
    passed(8);
    expect(r.accept(quota.data(), quota.size(), Quota, Origin::Bridge, at - 300000, true),
           "FUTURE_PACKET");
    assert(r.entries[Quota].at == at);
    passed(9);
    auto phone = replace(replace(music, "computer", "phone"), "15:00:00", "15:00:15");
    put(music, ComputerMusic, "OK");
    put(phone, PhoneMusic, "OK");
    assert(r.music(at + 30000) == PhoneMusic);
    passed(10);
    put(replace(replace(phone, "playing", "paused"), "15:00:15", "15:00:16"), PhoneMusic, "OK");
    assert(r.music(at + 30000) == ComputerMusic);
    passed(11);
    put(replace(phone, "15:00:15", "15:00:17"), PhoneMusic, "OK");
    r.entries[PhoneMusic].online = false;
    put(replace(read("examples/music.stopped.json"), "15:00:00", "15:00:01"), ComputerMusic, "OK");
    view.update(ui, r, at + 30000);
    assert(r.music(at + 30000) == ComputerMusic && !strcmp(ui.music.playback, "stopped"));
    passed(12);
    r.entries[ComputerMusic].online = false;
    view.update(ui, r, at + 30000);
    assert(r.music(at + 30000) == PhoneMusic && strstr(view.music, "cache") &&
           !strcmp(ui.music.playback, "playing"));
    passed(13);
    put(cal, Calendar, "SOURCE");
    assert(!ui.agenda);
    passed(14);
    r.configure("demo", u8"示例地点", "phone");
    put(cal, Calendar, "OK");
    view.update(ui, r, at + 60000);
    assert(!strcmp(ui.agenda, u8"暂无日程"));
    passed(15);
    view.update(ui, r, timestampMs("2026-11-29T00:01:00+08:00"));
    assert(!strcmp(ui.agenda, u8"等待今日日程") && ui.usage.yesterday == -1 &&
           ui.usage.lifetime > 0);
    passed(16);
    put(weather, Weather, "OK");
    view.update(ui, r, at + 60000);
    assert(ui.weather && std::string(ui.weatherPlace.data, ui.weatherPlace.size) == u8"示例地点");
    r.configure("demo", "B", "phone");
    assert(!r.entries[Weather].packet);
    put(weather, Weather, "SOURCE");
    auto next = replace(replace(weather, u8"示例地点", "B"), "15:00:00", "14:59:00");
    put(next, Weather, "OK");
    passed(17);
    view.update(ui, r, at + 60000);
    assert(ui.weather && !r.entries[Indoor].packet);
    passed(18);
    put(read("examples/device.status.json"), Device, "SOURCE");
    assert(!r.entries[Device].packet);
    passed(19);
    Receiver restarted;
    expect(restarted.accept(quota.data(), quota.size(), Quota, Origin::Cache, at + 60000, true),
           "OK");
    assert(restarted.quality(Quota, at + 60000) == Quality::Cached &&
           restarted.quality(Quota, at + 600000) == Quality::Stale);
    passed(20);
    char formatted[16];
    for (const auto &pair : {std::make_pair("2026-12-31T16:01:00Z","01-01 00:01"),
                             std::make_pair("2024-02-29T23:05:00+01:00","03-01 06:05"),
                             std::make_pair("2026-12-02T13:25:00+08:00","12-02 13:25"),
                             std::make_pair("invalid","--")}) {
        beijingTime(pair.first,formatted); assert(!strcmp(formatted,pair.second));
    }
    CacheTests::musicRecovery(music,replace(replace(music,"golden hour","Song B"),"15:00:00","15:00:30"),at);
    auto repo = read("examples/github.repositories.json");
    auto repoNewer = replace(repo, "07:00:00.000", "07:05:00.000");
    Receiver repos;
    bool changed = false;
    expect(repos.accept(repo.data(), repo.size(), GitHub, Origin::Bridge, at, true, false, &changed), "OK");
    assert(changed);
    auto original = repos.entries[GitHub].contentAt;
    expect(repos.accept(repoNewer.data(), repoNewer.size(), GitHub, Origin::Bridge,
                        at + 300000, true, false, &changed), "OK");
    assert(!changed && repos.entries[GitHub].contentAt == original &&
           repos.entries[GitHub].at == original + 300000);
    assert(repos.quality(GitHub, original + 2100000) == Quality::Stale);
    auto invalidSize = repo + std::string(16384, ' ');
    expect(repos.accept(invalidSize.data(), invalidSize.size(), GitHub, Origin::Bridge, at, true), "SIZE");
    assert(!BridgeClient::cacheAllowed(GitHub, false, repo.size()) &&
           BridgeClient::cacheAllowed(GitHub, true, GitHubMaxBytes) &&
           !BridgeClient::cacheAllowed(GitHub, true, GitHubMaxBytes + 1));
    auto cachePath = std::string(std::getenv("NIVEA_CACHE_TEST_DIR")) + "/github-cache.bin";
    CacheTests::save(cachePath, repo, false);
    Receiver rebooted;
    assert(CacheTests::load(cachePath, false, rebooted, 7, at, GitHub));
    assert(rebooted.quality(GitHub, at) == Quality::Cached);
    assert(!CacheTests::load(cachePath, false, rebooted, 8, at, GitHub));
    std::ofstream(cachePath, std::ios::binary | std::ios::trunc).put('X');
    assert(!CacheTests::load(cachePath, false, rebooted, 7, at, GitHub));
    PageChanges githubChanges;
    githubChanges.touch(GitHub, 1);
    assert(githubChanges.release(5001) == (1u << int(Page::GitHub)));
    std::cout << "PASS GitHub: content watermark, TTL, isolation from NVS, size, reboot, generation, torn record, page mask.\n";
    MountTests::run();
    CacheTests::run(replace(quota,"15:00:00","14:59:00"),quota,at);
    using namespace BridgeClient;
    for (int failure : {503, 500, -1, -2}) {
        unsigned calls = 0;
        assert(pollModules([](Slot) { return true; },
                           [&](Slot s) {
                               ++calls;
                               return s == Feed ? failure : 200;
                           },
                           []() { return true; }) == 200);
        assert(calls == 9);
    }
    unsigned legacyCalls = 0;
    assert(pollModules([](Slot) { return true; }, [&](Slot slot) {
        ++legacyCalls;
        return slot == GitHub ? 404 : 200;
    }, []() { return true; }) == 200 && legacyCalls == 9);
    int calls = 0;
    assert(pollModules([](Slot) { return true; },
                       [&](Slot) {
                           ++calls;
                           return 401;
                       },
                       []() { return true; }) == 401 &&
           calls == 1);
    assert(pollModules([](Slot) { return true; }, [](Slot) { return 200; },
                       []() { return false; }) < 0);
    WriteWindow writes;
    assert(writes.due(0));
    writes.started(UINT32_MAX - 99);
    assert(!writes.due(299899) && writes.due(299900));
    // Exercise the same post-decompression validation as on the target. CRC test
    // vectors here stand for the computed checksums supplied by the storage adapter.
    CacheHeader h{7, uint32_t(quota.size()), 0x1234};
    Receiver disk;
    assert(!restorePacket(disk, Quota, 8, h, quota.data(), quota.size(), h.crc, at));
    assert(!restorePacket(disk, Quota, 7, h, quota.data(), quota.size() - 1, h.crc, at));
    assert(!restorePacket(disk, Quota, 7, h, quota.data(), quota.size(), h.crc + 1, at));
    assert(restorePacket(disk, Quota, 7, h, quota.data(), quota.size(), h.crc, at));
    assert(!restorePacket(disk, Feed, 7, h, quota.data(), quota.size(), h.crc, at));
    assert(disk.quality(Quota, at) == Quality::Cached);
    expect(disk.accept(quota.data(), quota.size(), Quota, Origin::Bridge, at, false, true),
           "DUPLICATE");
    assert(disk.quality(Quota, at) == Quality::Stale);
    Receiver unsynced;
    auto ahead = replace(quota, "15:00:00", "16:00:00");
    expect(unsynced.accept(ahead.data(), ahead.size(), Quota, Origin::Bridge, UnknownTime, true),
           "OK");
    expect(unsynced.accept(quota.data(), quota.size(), Quota, Origin::Bridge, at, true), "OK");
    assert(unsynced.quality(Quota, at) == Quality::Live);
    std::cout << "PASS: module isolation, health policy, cache generation/length/checksum/slot, "
                 "write throttle and RTC recovery.\n";

    put(read("examples/codex.quota.unknown.json").replace(0, 0, " "), Quota, "CONFLICT");
    Receiver empty;
    auto zero = read("examples/codex.usage.zero.json");
    expect(empty.accept(zero.data(), zero.size(), Sync::Usage, Origin::Bridge, at, true), "OK");
    view.update(ui, empty, at);
    assert(ui.usage.sevenDays == 0);
    std::cout << "Reconnect restored source freshness without replacing the packet. All receiver "
                 "checks passed.\n";
}
