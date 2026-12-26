// Input: NI frames from the Java sender. Exercise the production BLE header,
// packet owner, schema validation, selection, projection and display code.
// RF, NimBLE and the FreeRTOS admission queue are not simulated here.
#include "ble_protocol.h"
#include "ble_packet.h"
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

static void render(const string &name, const ProductData &d, Page page = Page::Music) {
    Frame frame(Canvas::FrameBytes, 0xff);
    Canvas canvas(frame.data());
    Navigation n;
    n.page = page;
    drawPage(canvas, n, d);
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

int main(int argc, char **argv) {
    if (argc > 3 && std::strcmp(argv[1], "--captured") == 0) return replay(argc, argv);
    assert(argc == 2);
    const auto t = timestampMs("2026-12-26T07:21:05.013Z");
    const int offsets[] = {0,35000,38100,39100,40000,43000};
    const char *states[] = {"playing","playing","paused","playing","stopped","playing"};
    Receiver r;
    Projection projection;
    ProductData ui;
    bool beat = false;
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
            render("music", ui);
            render("overview", ui, Page::Overview);
            render("connections", ui, Page::Connections);
            assert(receive(r, raw, PhoneMusic, now, beat) == "DUPLICATE");
        }
        if (i == 2) render("paused", ui);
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
