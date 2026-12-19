// Deterministic 30-minute desktop replay. Link this same fixture against
// V0.45 and the candidate. Software dwell only, no simulated current.
#include <Arduino.h>
#include <cstdio>
#include <cassert>
#include "input.h"
#include "power_manager.h"
#include "ble_server.h"

TestSerial Serial;
static uint32_t tick, lastRx, bulk, radioMs, fastMs, cpu = 240, requests;
static bool idle = false;

uint32_t millis() { return tick; }
uint32_t getCpuFrequencyMhz() { return cpu; }
bool setCpuFrequencyMhz(uint32_t v) { cpu = v; return true; }
void Input::setLowPower(bool) {}
void BleServer::setLowPower(bool v) { if (idle != v) ++requests; idle = v; }
bool BleServer::connected() { return true; }
uint32_t BleServer::lastActivityMs() { return lastRx; }
namespace BleServer { uint32_t lastBulkMs() { return bulk; } }

int main() {
    Power::begin(0);
    unsigned partial = 0, frames = 0;
    for (tick = 0; tick < 1800000; ++tick) {
        if (tick % 20000 == 10000) lastRx = tick; // one-chunk status
        if (tick % 300000 >= 25000 && tick % 300000 < 25800 && tick % 40 == 0)
            lastRx = bulk = tick; // sustained transfer
        if (tick == 900000) Power::noteUserActivity(tick);
        Power::update(tick);
        if (tick % 60000 == 15000 || tick == 0 || tick == 900000) {
            const bool full = tick == 0 || tick == 900000;
            const uint32_t ms = full ? 1949 : 681;
            if (!full) ++partial;
            ++frames;
            assert(Power::noteWork(tick) && cpu == 240);
            fastMs += ms;
            if (!idle) radioMs += ms;
            tick += ms;
            Power::update(tick);
        }
        if (cpu == 240) ++fastMs;
        if (!idle) ++radioMs;
    }
    assert(frames == 32 && partial == 30);
    std::printf("MODEL window_ms=%u cpu_fast_ms=%u radio_fast_request_ms=%u radio_changes=%u full=2 partial=30\n",
                tick, fastMs, radioMs, requests);
}
