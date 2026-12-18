#include "input.h"
#include "services.h"

#include <Arduino.h>
#include "power_button.h"
#include <driver/rtc_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <TouchDrvGT911.hpp>
#include <Wire.h>
#include <utilities.h>
#include <atomic>

namespace {
constexpr uint8_t PrimaryAddress = 0x5d;
constexpr uint8_t AlternateAddress = 0x14;
constexpr uint32_t PollIntervalMs = 50;
constexpr uint8_t PointCountSlots = 16;  // The library transforms the reported four-bit count.

TouchDrvGT911 touch;
PowerButton button;
struct Edge { uint32_t time; bool down; };
StaticQueue_t edgeQueue;
uint8_t edgeStorage[16 * sizeof(Edge)];
QueueHandle_t edges;
std::atomic<bool> overflow{false};

void IRAM_ATTR buttonEdge() {
    Edge event{millis(), digitalRead(BUTTON_1) == LOW};
    if (!xQueueSendFromISR(edges, &event, nullptr))
        overflow.store(true, std::memory_order_relaxed);
}

// Replay both edges of a press even if an EPD waveform blocked the application.
PowerButton::Action pollButton() {
    if (overflow.exchange(false)) {
        xQueueReset(edges);
        button.reset(digitalRead(BUTTON_1) == LOW, millis());
        return PowerButton::None;
    }
    Edge e;
    while (xQueueReceive(edges, &e, 0)) {
        const auto action = button.update(!e.down, e.time);
        button.update(e.down, e.time);
        if (action != PowerButton::None) return action;
    }
    return button.update(digitalRead(BUTTON_1) == LOW, millis());
}
bool touchReady = false;
bool wasTouched = false;
uint32_t previousPoll = 0;
uint32_t pollIntervalMs = PollIntervalMs;
std::atomic<bool> touchPending{false};

void IRAM_ATTR touchInterrupt() { touchPending.store(true, std::memory_order_relaxed); }
}

bool Input::begin(TwoWire &wire, bool busReady, int width, int height)
{
    rtc_gpio_deinit(gpio_num_t(BUTTON_1));
    pinMode(BUTTON_1, INPUT_PULLUP);
    edges = xQueueCreateStatic(16, sizeof(Edge), edgeStorage, &edgeQueue);
    button.reset(digitalRead(BUTTON_1) == LOW, millis());
    attachInterrupt(digitalPinToInterrupt(BUTTON_1), buttonEdge, CHANGE);

    if (!busReady) {
        Serial.println("[INPUT] GT911 unavailable (I2C initialization failed)");
        return false;
    }

    // Match the diagnostic wake and address probe for the board's hardwired reset.
    pinMode(TOUCH_INT, OUTPUT);
    digitalWrite(TOUCH_INT, HIGH);
    const uint8_t address = Services::responds(wire, PrimaryAddress) ? PrimaryAddress : AlternateAddress;
    touch.setPins(-1, TOUCH_INT);
    touchReady = Services::responds(wire, address) && touch.begin(wire, address, BOARD_SDA, BOARD_SCL);
    if (!touchReady) {
        pinMode(TOUCH_INT, INPUT);
        Serial.println("[INPUT] GT911 unavailable");
        return false;
    }

    touch.setMaxCoordinates(width, height);
    touch.setSwapXY(true);
    touch.setMirrorXY(false, true);
    const uint8_t irqMode = touch.getInterruptMode();
    pinMode(TOUCH_INT, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(TOUCH_INT), touchInterrupt,
                    irqMode == 0 || irqMode == 3 ? RISING : FALLING);
    touchPending = true;
    Serial.printf("[INPUT] GT911 IRQ pin=IO%d mode=%u\n", TOUCH_INT, unsigned(irqMode));
    Serial.printf("[INPUT] GT911 ready at 0x%02X; IO%d configured\n", address, BUTTON_1);
    return true;
}

bool Input::poll(InputEvent &event)
{
    const auto action = pollButton();
    if (action != PowerButton::None) {
        event = InputEvent{};
        event.kind = action == PowerButton::Shutdown ? InputKind::Shutdown : InputKind::UserPressed;
        return true;
    }

    const uint32_t now = millis();
    const bool signaled = touchPending.exchange(false, std::memory_order_relaxed);
    if (!touchReady || (!signaled && now - previousPoll < (wasTouched ? PollIntervalMs : pollIntervalMs))) {
        return false;
    }
    previousPoll = now;

    int16_t x[PointCountSlots] = {};
    int16_t y[PointCountSlots] = {};
    const uint8_t count = touch.getPoint(x, y, InputEvent::MaxPoints);
    if (count > InputEvent::MaxPoints) {
        Serial.printf("[INPUT] Invalid GT911 point count: %u\n", count);
        return false;
    }
    if (count == 0 && !wasTouched) {
        return false;
    }

    wasTouched = count > 0;
    event = InputEvent{};
    event.count = count;
    for (uint8_t point = 0; point < count; ++point) {
        event.points[point] = {x[point], y[point]};
    }
    return true;
}
void Input::setLowPower(bool enabled)
{
    pollIntervalMs = enabled ? 250 : PollIntervalMs;
}
