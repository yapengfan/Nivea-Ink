#pragma once
#include <Arduino.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Only loopTask waits on this notification. No payload is carried here:
// authoritative events stay in the input and BLE queues. EPD workers have
// their own notification slots. Never clear a pending wake before blocking.
namespace LoopWake {
extern TaskHandle_t owner;
inline void begin() { owner = xTaskGetCurrentTaskHandle(); }
inline void notify() {
    if (owner) xTaskNotifyGive(owner);
}
inline bool wait(uint32_t ms) {
    // Drain coalesced edges in the same pass. Yield one tick if work
    // remains due, avoiding a hot spin during long input bursts.
    if (!ms) {
        vTaskDelay(1);
        return false;
    }
    const TickType_t ticks = pdMS_TO_TICKS(ms);
    return ulTaskNotifyTake(pdTRUE, ticks ? ticks : 1) != 0;
}
} // namespace LoopWake
#else
namespace LoopWake { void wait(uint32_t ms); }
#endif
