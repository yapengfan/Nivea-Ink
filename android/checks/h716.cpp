// Input: NI frames from the Java sender. Exercise the production BLE header,
// packet owner, schema validation, selection, projection and display code.
// RF, NimBLE and the FreeRTOS admission queue are not simulated here.
#include "ble_protocol.h"
#include "ble_packet.h"
#include "phone_overlay.h"
#include "calendar_range.h"
#include "sync_view.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

using namespace Sync;
using std::string;
using std::string_view;
using Frame = std::vector<uint8_t>;

static uint32_t crc32(const string &data) {
    uint32_t crc = ~0u;
    for (unsigned char b : data) {
        crc ^= b;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320u : 0);
    }
    return ~crc;
}

static string load(const string &path, int id) {
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    BlePoc::ChunkHeader first{};
    string data;
    unsigned count = 0;
    while (in.peek() != EOF) {
        int high = in.get();
        int size = high * 256 + in.get();
        assert(size > 16 && size <= 512);
        Frame frame(size);
        in.read(reinterpret_cast<char *>(frame.data()), size);
        assert(in.good());
        BlePoc::ChunkHeader h{};
        assert(BlePoc::decodeHeader(frame.data(), size, h));
        if (!count) first = h;
        assert(h.msgId == id && h.chunkIdx == count && h.chunkTotal == first.chunkTotal);
        assert(h.crc32 == first.crc32 && h.totalLen == first.totalLen);
        data.append(reinterpret_cast<char *>(frame.data() + BlePoc::kHeaderBytes), size - BlePoc::kHeaderBytes);
        ++count;
    }
    assert(count == first.chunkTotal && data.size() == first.totalLen && crc32(data) == first.crc32);
    std::cout << "PASS id=" << id << " chunks=" << count << " bytes=" << data.size() << " CRC32\n";
    return data;
}

static string receive(Receiver &r, const string &raw, Slot slot, int64_t time, bool &heartbeat) {
    BlePacket packet;
    Body copy(static_cast<char *>(std::malloc(raw.size() + 1)));
    assert(copy);
    std::memcpy(copy.get(), raw.c_str(), raw.size() + 1);
    assert(packet.parse(std::move(copy), raw.size()));
    assert((*packet.doc)["type"] == "music.current");
    assert(((*packet.doc)["source"] == "phone" ? PhoneMusic : ComputerMusic) == slot);
    return r.accept(packet.bytes.get(), packet.size, slot, Origin::Bridge, time, true, false,
                    nullptr, std::move(packet.doc), nullptr, &heartbeat);
}

static Frame pixels(const ProductData &d, Page page) {
    Frame frame(Canvas::FrameBytes, 0xff);
    Canvas canvas(frame.data());
    Navigation n;
    n.page = page;
    drawPage(canvas, n, d);
    return frame;
}

static void render(const string &name, const ProductData &d, Page page = Page::Music) {
    auto frame = pixels(d, page);
    Canvas canvas(frame.data());
    std::ofstream out(name + ".pgm", std::ios::binary);
    out << "P5\n960 540\n255\n";
    for (int y = 0; y < Canvas::Height; ++y)
        for (int x = 0; x < Canvas::Width; ++x)
            out.put(static_cast<char>(canvas.sample(x, y) * 17));
    assert(out.good());
}

static string_view view(Text t) { return {t.data, t.size}; }

// Recheck independently captured synthetic GATT writes from the virtual peer.
// Replay in transmission order. Use the packet clock, not the test PC's clock.
static int replay(int argc, char **argv) {
    Receiver r;
    Projection projection;
    ProductData ui;
    bool beat = false;
    for (int i = 3; i < argc; ++i) {
        string raw = load(string(argv[2]) + "/test-" + argv[i] + ".bin", std::stoi(argv[i]));
        Doc d;
        assert(parseDocument(raw.data(), raw.size(), d));
        assert(d["schemaVersion"] == 1 && d["source"] == "phone");
        auto now = timestampMs(d["updatedAt"].GetString());
        assert(now != UnknownTime);
        assert(receive(r, raw, PhoneMusic, now, beat) == "OK");
        projection.update(ui, r, now);
        assert(r.music(now) == PhoneMusic && ui.phoneData);
        auto &data = d["data"];
        assert(data["playbackState"] == ui.music.playback);
        if (data["track"].IsObject()) {
            assert(view(ui.music.title) == data["track"]["title"].GetString());
            assert(view(ui.music.artist) == data["track"]["artist"].GetString());
        } else assert(view(ui.music.title) == u8"暂无播放");
        assert(view(ui.music.source) == d["provider"].GetString());
        render(string("gatt-") + argv[i], ui);
    }
    std::cout << "PASS virtual GATT replay: " << (argc - 3)
              << " writesets through H716 schema, receiver, projection and renderer\n";
    return 0;
}

// Use actual Java wire bytes. OTA, RF and controller bonding are out of scope.
static void mobile(const string &dir) {
    const auto now = timestampMs("2026-12-26T07:21:05.013Z");
    auto parse = [&](int id) {
        auto raw = load(dir + "/" + std::to_string(id) + ".bin", id);
        BlePacket p;
        Body bytes(static_cast<char *>(std::malloc(raw.size()+1)));
        assert(bytes);
        std::memcpy(bytes.get(),raw.c_str(),raw.size()+1);
        assert(p.parse(std::move(bytes),raw.size()));
        return p;
    };
    unsigned failures = 0;
    auto check = [&](const char *what, bool ok) {
        std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
        if (!ok) ++failures;
    };
    Receiver r;
    r.configure("Open-Meteo","Test","computer", true);
    Projection projection;
    ProductData ui;
    PhoneOverlay gh, cal;
    auto accept = [&](Receiver &dst, int id, Slot slot, PhoneOverlay *overlay, int64_t at) {
        auto p = parse(id);
        auto &d = *p.doc;
        if (slot == Calendar && d.HasMember("payload"))
            assert(p.unwrap(d["payload"],65536));
        if (slot == Quota) {
            assert(d["payload"]["status"] == "cached");
            assert(p.unwrap(d["payload"]["snapshot"],65536));
        }
        bool changed = false;
        auto result = overlay ? overlay->put(dst,slot,p.bytes.get(),p.size,at,changed,std::move(p.doc))
                              : dst.accept(p.bytes.get(),p.size,slot,Origin::Bridge,at,slot!=Quota,
                                           false,&changed,std::move(p.doc));
        std::cout << "Receiver " << id << " -> " << result << std::endl;
        return string(result);
    };
    check("legacy GitHub path refuses mobile extension",accept(r,603,GitHub,nullptr,now)!="OK");
    check("default PC calendar binding untouched",accept(r,604,Calendar,nullptr,now)!="OK");
    check("phone weather",accept(r,601,Weather,nullptr,now)=="OK");
    check("phone news",accept(r,602,News,nullptr,now)=="OK");
    check("public repo view",accept(r,603,GitHub,&gh,now)=="OK" && gh.active());
    check("selected calendar",accept(r,604,Calendar,&cal,now)=="OK" && cal.active());
    check("quota snapshot keeps its age",accept(r,605,Quota,nullptr,now)=="OK" &&
        r.quality(Quota,now)==Quality::Cached && r.quality(Quota,now+601000)==Quality::Stale);
    projection.update(ui,r,now);
    check("actual Today weather",view(ui.weatherPlace)=="Test");
    check("mobile rows and marks",ui.eventCount==4 && ui.news.count==1 && ui.github.count==1);
    render("phone-today",ui,Page::Today);
    render("phone-github",ui,Page::GitHub);
    render("phone-news",ui,Page::News);
    render("phone-quota",ui,Page::Overview);
    for(int id: {606,607,608,609}) {
        auto p=parse(id);
        assert((*p.doc)["type"]=="nivea.phone.range");
        assert(p.unwrap((*p.doc)["payload"],CalendarEvents::MaxBody));
        auto &d=*p.doc;
        using namespace CalendarEvents;
        Request q{d["first"].GetInt(),d["day"].GetInt(),d["offset"].GetInt()};
        Result out{};
        bool valid=readRangeValue(d,q,out);
        if (id==606) valid=valid && out.total==4 && out.count==3 && out.rows[0].allDay &&
            out.marks[9] && out.marks[10] && !out.marks[11] && out.rows[1].spans;
        if (id==607) valid=valid && out.total==4 && out.count==1;
        if (id==608) valid=valid && out.status==Status::Error;
        if (id==609) valid=valid && out.status==Status::Empty;
        check("range projection and page",valid);
        ++q.day;
        check("wrong date rejected",!readRangeValue(d,q,out));
    }
    check("end of mobile session",gh.restore(r.entries[GitHub]) && cal.restore(r.entries[Calendar]) &&
                                    !gh.active() && !cal.active());
    projection.update(ui,r,now);
    check("no ghost records",ui.eventCount==0 && ui.github.count==0);
    auto packet = parse(604);
    string pc(packet.bytes.get(),packet.size);
    pc.replace(pc.find("\"phone\""),7,"\"computer\"");
    Doc doc;
    assert(parseDocument(pc.data(),pc.size(),doc));
    rapidjson::StringBuffer buf;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buf);
    doc["payload"].Accept(writer);
    check("desktop calendar independently present",
          string(r.accept(buf.GetString(),buf.GetSize(),Calendar,Origin::Bridge,now,true))=="OK");
    auto *saved=r.entries[Calendar].packet.get();
    check("future first packet rejected without losing PC entry",
        accept(r,604,Calendar,&cal,now-200000)!="OK" && !cal.active() && r.entries[Calendar].packet.get()==saved);
    check("empty mobile day hides PC only for duration of session",
          accept(r,611,Calendar,&cal,now)=="OK" && r.entries[Calendar].packet.get()!=saved &&
          cal.restore(r.entries[Calendar]) && saved && r.entries[Calendar].packet.get()==saved);
    Receiver disabled;
    check("disabled calendar does not accept phone",accept(disabled,604,Calendar,&cal,now)!="OK");
    check("no repositories",accept(r,610,GitHub,&gh,now)=="OK");
    check("empty feed",accept(disabled,612,News,nullptr,now)=="OK");
    if (std::ifstream(dir+"/621.bin").good()) {
        Receiver sample;
        sample.configure("Open-Meteo","Paris","computer",true);
        PhoneOverlay git;
        for(int id:{621,622,623}) {
            auto p=parse(id);
            auto at=timestampMs((*p.doc)["updatedAt"].GetString());
            check("captured public data",accept(sample,id,id==621?Weather:id==622?GitHub:News,
                                                 id==622?&git:nullptr,at)=="OK");
        }
        projection.update(ui,sample,sample.entries[Weather].at);
        check("real payloads reach UI",ui.github.count>0 && ui.news.count>0 && view(ui.weatherPlace)=="Paris");
    }
    if (failures) { std::cerr << failures << " mobile checks failed" << std::endl; exit(1); }
    std::cout << "PASS mobile adapter, legacy boundaries, private overlays, pagination and expiry" << std::endl;
}

// One complete opt-in session from the Android validation app. Replay only
// test calendars, public feeds and generated quota values, never a phone dump.
static int captureAll(int argc, char **argv) {
    Receiver receiver;
    receiver.configure("Open-Meteo", "", "computer", true);
    PhoneOverlay calendar, repositories;
    Projection projection;
    ProductData ui;
    int64_t now = UnknownTime;
    bool range = false;
    for (int i=3; i<argc; ++i) {
        auto raw = load(string(argv[2]) + "/test-" + argv[i] + ".bin", std::stoi(argv[i]));
        BlePacket p;
        Body bytes(static_cast<char *>(std::malloc(raw.size()+1)));
        assert(bytes);
        std::memcpy(bytes.get(), raw.c_str(), raw.size()+1);
        assert(p.parse(std::move(bytes), raw.size()));
        auto &d = *p.doc;
        const string type = d["type"].GetString();
        if (type == "nivea.phone.range") {
            assert(calendar.active());
            assert(p.unwrap(d["payload"],CalendarEvents::MaxBody));
            const auto &data = *p.doc;
            CalendarEvents::Request q{data["first"].GetInt(),data["day"].GetInt(),data["offset"].GetInt()};
            CalendarEvents::Result out{};
            assert(CalendarEvents::readRangeValue(data, q, out));
            assert(out.total > 0 && out.count > 0 && out.count <= 3);
            std::cout << "PASS selected day count=" << out.total << " offset=" << q.offset << '\n';
            range = true;
            continue;
        }
        Slot slot = Count;
        PhoneOverlay *layer = nullptr;
        if (type == "music.current") slot = PhoneMusic;
        else if (type == "weather.current") slot = Weather;
        else if (type == "news.rss") slot = News;
        else if (type == "nivea.phone.github") { slot = GitHub; layer = &repositories; }
        else if (type == "nivea.phone.calendar") {
            slot = Calendar; layer = &calendar;
            assert(p.unwrap(d["payload"],65536));
        } else if (type == "nivea.quota.snapshot") {
            slot = Quota;
            assert(d["payload"]["status"]=="cached");
            assert(p.unwrap(d["payload"]["snapshot"],65536));
        }
        assert(slot != Count);
        const auto at = timestampMs((*p.doc)["updatedAt"].GetString());
        assert(at != UnknownTime);
        if (now == UnknownTime || at > now) now = at;
        bool changed = false;
        const char *code = layer ?
            layer->put(receiver, slot, p.bytes.get(), p.size, now, changed, std::move(p.doc)) :
            receiver.accept(p.bytes.get(), p.size, slot, Origin::Bridge, now, slot!=Quota,
                            false, &changed, std::move(p.doc));
        std::cout << type << " -> " << code << std::endl;
        assert(!std::strcmp(code, "OK"));
    }
    projection.update(ui, receiver, now);
    assert(receiver.music(now)==PhoneMusic && ui.phoneData && ui.music.title.size);
    assert(ui.eventCount > 0 && range && calendar.active() && repositories.active());
    assert(ui.github.count && ui.news.count && ui.news.cached && ui.weatherPlace.size);
    assert(receiver.quality(Quota,now)==Quality::Cached && receiver.quality(Weather,now)==Quality::Live);
    for (auto page : {Page::Music,Page::Today,Page::Overview,Page::GitHub,Page::News})
        render("mobile-" + std::to_string(int(page)),ui,page);
    std::cout << "PASS captured GATT -> H716, feeds=" << ui.news.count << " repos=" << ui.github.count
              << " calendar=" << ui.eventCount << " quota=cached news=cached, 5 page renders\n";
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 3 && std::strcmp(argv[1], "--mobile-capture") == 0) return captureAll(argc, argv);
    if (argc > 3 && std::strcmp(argv[1], "--captured") == 0) return replay(argc, argv);
    assert(argc == 2);
    mobile(argv[1]);
    const auto t = timestampMs("2026-12-26T07:21:05.013Z");
    const int offsets[] = {0,35000,38100,39100,40000,43000};
    const char *states[] = {"playing","playing","paused","playing","stopped","playing"};
    Receiver r;
    Projection projection;
    ProductData ui;
    bool beat = false;
    Frame musicPlaying, overviewPlaying;
    for (int i = 0; i < 6; i++) {
        string raw = load(string(argv[1]) + "/" + std::to_string(i) + ".bin", 500+i);
        auto now = t + offsets[i];
        if (i == 0) assert(receive(r, raw, PhoneMusic, t - 120001, beat) == "FUTURE_PACKET");
        auto result = receive(r, raw, PhoneMusic, now, beat);
        if (result != "OK") { std::cerr << "Reject " << i << ": " << result << '\n'; return 1; }
        assert(beat == (i == 1));
        assert(r.entries[PhoneMusic].at == now && r.music(now) == PhoneMusic);
        assert(r.quality(PhoneMusic, now) == Quality::Live);
        assert(r.quality(PhoneMusic, now+60000) == Quality::Stale);
        projection.update(ui, r, now);
        assert(ui.phoneData && string(ui.music.playback) == states[i]);
        if (i == 0) {
            assert(view(ui.music.title) == u8"海岸线 / Blue Hour" && view(ui.music.artist) == u8"林雨");
            assert(view(ui.music.source) == u8"手机 · 网易云音乐");
            musicPlaying = pixels(ui, Page::Music);
            overviewPlaying = pixels(ui, Page::Overview);
            render("music", ui);
            render("overview", ui, Page::Overview);
            render("connections", ui, Page::Connections);
            assert(receive(r, raw, PhoneMusic, now, beat) == "DUPLICATE");
        }
        if (i == 1) {
            assert(pixels(ui, Page::Music) == musicPlaying);
            assert(pixels(ui, Page::Overview) == overviewPlaying);
        }
        if (i == 2) {
            assert(pixels(ui, Page::Music) != musicPlaying);
            assert(pixels(ui, Page::Overview) != overviewPlaying);
            render("paused", ui);
            std::cout << "PASS Android fixture packets: 35 s heartbeat changes no pixels, pause changes both pages\n";
        }
        if (i == 3) {
            assert(view(ui.music.title) == u8"日本語 · L’été" && view(ui.music.artist) == u8"—");
            render("no-artist", ui);
        }
        if (i == 4) assert(view(ui.music.title) == u8"暂无播放");
        if (i == 5) {
            assert(ui.music.title.size == 3 * 256);
            render("long", ui);
        }
    }
    string first = load(string(argv[1]) + "/0.bin", 500);
    assert(receive(r, first, PhoneMusic, t + 44000, beat) == "OLD_PACKET");
    // Windows reconnect: a cached phone entry never wins against live PC playback.
    r.entries[PhoneMusic].online = false;
    auto pc = first;
    const auto source = pc.find("\"phone\"");
    assert(source != string::npos);
    pc.replace(source, 7, "\"computer\"");
    assert(receive(r, pc, ComputerMusic, t + 44000, beat) == "OK");
    assert(r.music(t + 44000) == ComputerMusic);
    r.entries[ComputerMusic].online = false;
    auto current = load(string(argv[1]) + "/5.bin", 505);
    assert(receive(r, current, PhoneMusic, t + 45000, beat) == "DUPLICATE");
    assert(r.music(t + 45000) == PhoneMusic);
    std::cout << "PASS Music, Overview, phone/PC arbitration, playing/paused/stopped, "
                 "metadata, long title, heartbeat, stale, duplicate, future and old\n";
}
