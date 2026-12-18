// Compare the two legacy routing DOMs + Receiver with the single-DOM path.
// No radio, cache writes or device timings. Compile -O2 without NDEBUG.
#include "receiver.h"
#ifndef BASELINE
#include "ble_packet.h"
#include "calendar_range.h"
#include "usage_today.h"
#include "calendar_snapshot.h"
#endif
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <cstring>
using namespace Sync;

static std::string read(const char *path) {
    std::ifstream file(path, std::ios::binary);
    assert(file);
    std::ostringstream out;
    out << file.rdbuf();
    return out.str();
}
#ifndef BASELINE
static bool parse(BlePacket &p, const std::string &text) {
    Body buf(static_cast<char *>(std::malloc(text.size()+1)));
    std::memcpy(buf.get(), text.c_str(), text.size()+1);
    return p.parse(std::move(buf), text.size());
}
static void check() {
    BlePacket packet;
    assert(!parse(packet, "{\"type\":"));
    assert(!parse(packet, std::string("{}\0{}",5)));
    assert(!parse(packet, std::string(65537,' ')));
    assert(!parse(packet, "{\"x\":\"\xff\"}"));
    assert(!parse(packet, "{\"x\":[[[[[[[[[[[[1]]]]]]]]]]]]}"));
    const auto original = read("examples/codex.quota.json");
    const auto text = std::string("{\"type\":\"nivea.quota.snapshot\",\"payload\":{\"status\":\"stale\",\"snapshot\":")+original+"}}";
    assert(parse(packet, text));
    auto &value = (*packet.doc)["payload"]["snapshot"];
    assert(!packet.unwrap(value, 1));
    assert(packet.unwrap(value, 65536));
    const auto wire = std::string(packet.bytes.get(),packet.size);
    Receiver r;
    bool changed = false;
    const Doc *owned = packet.doc.get();
    assert(!strcmp(r.accept(packet.bytes.get(),packet.size,Quota,Origin::Bridge,UnknownTime,false,true,
                            &changed,std::move(packet.doc)),"OK"));
    assert(changed && r.entries[Quota].packet.get()==owned && r.entries[Quota].sourceStale);
    assert(wire==packet.bytes.get());
    packet.bytes.reset();
    assert((*owned)["type"]=="codex.quota");
    assert(!strcmp(r.accept(wire.data(),wire.size(),Quota,Origin::Bridge,UnknownTime,true),"DUPLICATE"));
    assert(!r.entries[Quota].sourceStale);
    assert(parse(packet,"{\"type\":\"codex.quota\","+original.substr(1)));
    assert(!strcmp(r.accept(packet.bytes.get(),packet.size,Quota,Origin::Bridge,UnknownTime,true,false,
                            nullptr,std::move(packet.doc)),"JSON"));
    assert(parse(packet,R"({"payload":{"tokens":42,"source":"local","timezone":"UTC","date":"2026-12-18","observedAt":"2026-12-18T11:00:00Z"}})"));
    assert(packet.unwrap((*packet.doc)["payload"],UsageTodayMaxBody));
    assert(usageObservationValue(*packet.doc).tokens==42);
    CalendarSnapshot c;
    assert(parse(packet,R"({"mode":"live","modules":{"calendar.today":{"status":"no_data","snapshot":null}},"errors":{"calendar.today":"Calendar not configured"}})"));
    assert(calendarSnapshotValue(*packet.doc,c) && c.reason==CalendarReason::Unconfigured);
    puts("PASS malformed/NUL/UTF8/depth/size, duplicate fields, nested quota, DOM ownership, raw cache, observation and calendar");
}
#endif
static void bench(const char *file, Slot slot) {
    const auto body = read(file);
    const auto n=body.size();
    constexpr unsigned runs=1500;
    Receiver r;
    size_t capacity=0;
    auto start=std::chrono::steady_clock::now();
    for (unsigned i=0; i<runs; ++i) {
        const char *result;
#ifdef BASELINE
        std::string copy(body.data(),n);
        rapidjson::Document a,b;
        a.Parse<rapidjson::kParseValidateEncodingFlag>(copy.data(),n);
        b.Parse<rapidjson::kParseValidateEncodingFlag>(copy.data(),n);
        assert(a.IsObject() && b.IsObject() && a["type"]==types[slot] && b["type"]==types[slot]);
        capacity=a.GetAllocator().Capacity()+b.GetAllocator().Capacity();
        auto queued=std::unique_ptr<char[]>(new char[n+1]);
        memcpy(queued.get(),copy.c_str(),n+1);
        result=r.accept(queued.get(),n,slot,Origin::Bridge,UnknownTime,true);
#else
        BlePacket packet;
        assert(parse(packet,body));
        assert((*packet.doc)["type"]==types[slot]);
        capacity=0;
        result=r.accept(packet.bytes.get(),n,slot,Origin::Bridge,UnknownTime,true,false,
                        nullptr,std::move(packet.doc));
#endif
        assert(!strcmp(result,i?"DUPLICATE":"OK"));
        capacity+=r.entries[slot].packet->GetAllocator().Capacity();
    }
    auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/runs;
    printf("%s bytes=%zu iterations=%u mean_us=%.3f sum_DOM_capacity_B=%zu\n",file,n,runs,us,capacity);
}
int main() {
#ifndef BASELINE
    check();
#endif
    bench("examples/codex.quota.json",Quota);
    bench("examples/codex.usage.json",Usage);
    bench("examples/github.repositories.json",GitHub);
}
