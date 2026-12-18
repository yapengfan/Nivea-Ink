#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>

// Only the two PCF8563 transactions used by Services.
struct TwoWire {
    uint8_t reg[9]{0x08, 0, 0xd6, 0x12, 0x20, 0x3f, 7, 0x9f, 0xff};
    unsigned bytes = 9, at = 0, writes = 0;
    bool nack = false, failedWrite = false;
    bool begin(int, int) { return true; }
    void beginTransmission(uint8_t addr) { assert(addr == 0x51); }
    size_t write(uint8_t address) { at = address; return 1; }
    size_t write(const uint8_t *data, size_t n) {
        assert(at == 2 && n == 7);
        ++writes;
        if (!failedWrite) std::memcpy(reg + at, data, n);
        return n;
    }
    int endTransmission(bool = true) { return nack || (at == 2 && failedWrite); }
    size_t requestFrom(uint8_t address, uint8_t n) {
        assert(address == 0x51 && !at && n == 9);
        return bytes;
    }
    int read() { assert(at < bytes); return reg[at++]; }
};
extern TwoWire Wire;
