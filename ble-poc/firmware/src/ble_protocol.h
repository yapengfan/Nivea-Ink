#pragma once
#include <cstddef>
#include <cstdint>

namespace BlePoc {

// Custom 128-bit UUIDs for Nivea Ink BLE PoC
constexpr const char *kDeviceName = "Nivea-Ink-POC";
constexpr const char *kServiceUuid = "4e495645-4100-4000-8000-000000000001";
constexpr const char *kRxCharUuid = "4e495645-4100-4000-8000-000000000002";
constexpr const char *kAckCharUuid = "4e495645-4100-4000-8000-000000000003";

// Application-layer chunk header (16 bytes, little-endian)
// [0..1]   magic: 'N', 'I' (0x4E, 0x49)
// [2..3]   msg_id: uint16
// [4..5]   chunk_idx: uint16 (0 .. chunk_total - 1)
// [6..7]   chunk_total: uint16 (>= 1)
// [8..11]  total_len: uint32 (1 .. kMaxPayloadBytes)
// [12..15] crc32: uint32 (IEEE 802.3 CRC32 of complete JSON payload)
constexpr uint8_t kMagic0 = 'N';
constexpr uint8_t kMagic1 = 'I';
constexpr size_t kHeaderBytes = 16;
constexpr size_t kMaxPayloadBytes = 65536;

struct ChunkHeader {
    uint16_t msgId;
    uint16_t chunkIdx;
    uint16_t chunkTotal;
    uint32_t totalLen;
    uint32_t crc32;
};

inline uint16_t readU16Le(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32Le(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline bool decodeHeader(const uint8_t *data, size_t len, ChunkHeader &out) {
    if (!data || len <= kHeaderBytes) {
        return false;
    }
    if (data[0] != kMagic0 || data[1] != kMagic1) {
        return false;
    }
    out.msgId = readU16Le(data + 2);
    out.chunkIdx = readU16Le(data + 4);
    out.chunkTotal = readU16Le(data + 6);
    out.totalLen = readU32Le(data + 8);
    out.crc32 = readU32Le(data + 12);
    if (out.chunkTotal == 0 || out.chunkIdx >= out.chunkTotal) {
        return false;
    }
    if (out.totalLen == 0 || out.totalLen > kMaxPayloadBytes) {
        return false;
    }
    return true;
}

} // namespace BlePoc
