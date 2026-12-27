#pragma once
#include "receiver.h"
#include <cstdlib>
#include <cstring>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace Sync {
struct FreeBody { void operator()(char *p) const { std::free(p); } };
using Body = std::unique_ptr<char, FreeBody>;

// The original bytes remain intact for cache CRC and later writes. The DOM
// owns all strings; it never aliases the RX buffer or a stack allocator.
struct BlePacket {
    uint32_t generation = 0;
    Body bytes;
    size_t size = 0;
    std::unique_ptr<Doc> doc;

    bool parse(Body wire, size_t length) {
        bytes = std::move(wire);
        size = length;
        doc.reset(new Doc);
        return parseDocument(bytes.get(), size, *doc) && doc->IsObject();
    }

    // Only transport envelopes need a standalone, size-bounded inner wire
    // representation. Reuse the RX allocation whenever it fits.
    bool unwrap(V &value, size_t limit) {
        using Buffer = rapidjson::GenericStringBuffer<rapidjson::UTF8<>, Allocator>;
        Buffer buf;
        rapidjson::Writer<Buffer> writer(buf);
        if (!value.Accept(writer) || buf.GetSize() > limit) return false;
        if (buf.GetSize() > size) {
            Allocator allocator;
            bytes.reset(static_cast<char *>(allocator.Malloc(buf.GetSize() + 1)));
        }
        size = buf.GetSize();
        std::memcpy(bytes.get(), buf.GetString(), size + 1);
        V inner;
        inner.Swap(value);
        static_cast<V &>(*doc).Swap(inner);
        return true;
    }
};
} // namespace Sync
