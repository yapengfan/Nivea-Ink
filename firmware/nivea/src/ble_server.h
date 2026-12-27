#pragma once
#include <cstddef>
#include <stdint.h>
namespace Sync { struct BlePacket; }
namespace BleServer {
using Delivery = bool (*)(Sync::BlePacket &);
void begin(Delivery);
void poll();
void pollBeforeWave();
void reportTraffic();
uint32_t nextWaitMs(uint32_t now);
void stopForSleep();
bool connected();
uint32_t generation();
bool ready();
uint32_t lastActivityMs();
uint32_t lastBulkMs();
void setLowPower(bool lowPower);
void setRequest(int first, int day, int offset);
}
