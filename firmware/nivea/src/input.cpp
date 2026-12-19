#include "input.h"
#include "services.h"

#include <Arduino.h>
#include "power_button.h"
#include "touch_power.h"
#include "loop_wake.h"
#include "input_capture.h"
#include <freertos/semphr.h>
#include <esp_system.h>
#include <driver/rtc_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <TouchDrvGT911.hpp>
#include <Wire.h>
#include <utilities.h>
#include <atomic>
#if defined(NIVEA_AUTO_PM)
#include <driver/gpio.h>
#include <hal/gpio_ll.h>
#endif

namespace {
constexpr uint32_t PollIntervalMs = 50;
constexpr uint8_t PointCountSlots = 16;  // The library transforms the reported four-bit count.

TouchDrvGT911 touch;
// TouchDrvGT911::wakeup requires begin() and its sleep() discards the I2C
// result. Keep the same register command, but verify ACK on the shared RTC bus.
struct TouchPort {
    TwoWire &wire;
    void driveHigh() {
        pinMode(TOUCH_INT, OUTPUT);
        digitalWrite(TOUCH_INT, HIGH);
    }
    void driveLow() {
        pinMode(TOUCH_INT, OUTPUT_OPEN_DRAIN);
        digitalWrite(TOUCH_INT, LOW);
    }
    void release() { pinMode(TOUCH_INT, INPUT); }
    void waitMs(unsigned ms) { delay(ms); }
    void waitUs(unsigned us) { delayMicroseconds(us); }
    bool responds(uint8_t address) { return Services::responds(wire, address); }
    bool bind(uint8_t address) { return touch.begin(wire, address, BOARD_SDA, BOARD_SCL); }
    void ackRelease() { touch.getPoint(); }
    bool write(uint8_t address, const uint8_t *data, size_t length) {
        wire.beginTransmission(address);
        const size_t sent = wire.write(data, length);
        return wire.endTransmission() == 0 && sent == length;
    }
};
uint8_t touchAddress = 0;

#if defined(NIVEA_AUTO_PM)
// gpio_wakeup_enable() replaces int_type. Restore an edge immediately on
// the first ISR to avoid a level interrupt storm until loopTask resumes.
constexpr auto keyPin = gpio_num_t(BUTTON_1), touchPin = gpio_num_t(TOUCH_INT);
volatile bool wakeArmed = false;
gpio_int_type_t touchEdge = GPIO_INTR_NEGEDGE;
#endif
PowerButton button;
ButtonEdges edges;
portMUX_TYPE edgeMux = portMUX_INITIALIZER_UNLOCKED;

bool keyPending() {
    portENTER_CRITICAL(&edgeMux);
    const bool pending = edges.pending();
    portEXIT_CRITICAL(&edgeMux);
    return pending;
}

// Keep this IRAM routine local. A weak inline copy can put the Xtensa
// literal pool beyond L32R range at link time.
void IRAM_ATTR wakeFromISR(TaskHandle_t target) {
    BaseType_t wake = pdFALSE;
    if (target) vTaskNotifyGiveFromISR(target, &wake);
    if (wake) portYIELD_FROM_ISR();
}

void IRAM_ATTR buttonEdge() {
#if defined(NIVEA_AUTO_PM)
    if (wakeArmed) gpio_ll_set_intr_type(&GPIO, keyPin, GPIO_INTR_ANYEDGE);
#endif
    portENTER_CRITICAL_ISR(&edgeMux);
    const bool down = digitalRead(BUTTON_1) == LOW;
    const auto now = millis();
    const bool wake = !edges.pending();
    edges.push(now, down);
    portEXIT_CRITICAL_ISR(&edgeMux);
    if (wake) wakeFromISR(LoopWake::owner);
}

// The loop owns the state machine. Take the fallback pin sample with
// an empty queue under the same lock so it cannot overtake an older IRQ.
PowerButton::Action pollButton() {
    for (;;) {
        ButtonEdges::Burst b;
        portENTER_CRITICAL(&edgeMux);
        const bool lost = edges.overflowed();
        if (lost) edges.clear();
        if (!edges.pop(b)) {
            const bool down = digitalRead(BUTTON_1) == LOW;
            const auto now = millis();
            portEXIT_CRITICAL(&edgeMux);
            if (lost) {
                button.reset(down, now);
                return PowerButton::None;
            }
            return button.update(down, now);
        }
        portEXIT_CRITICAL(&edgeMux);
        const auto action = button.replay(b.first, b.last, b.down, b.toggled);
        if (action != PowerButton::None) return action;
    }
}
bool touchReady = false;
bool wasTouched = false;
uint32_t previousPoll = 0;
uint32_t pollIntervalMs = PollIntervalMs;
std::atomic<bool> touchPending{false};

TouchCapture captured;
TaskHandle_t sampler = nullptr;
std::atomic<TaskHandle_t> receiver{nullptr};
StaticSemaphore_t tokenStorage;
SemaphoreHandle_t token;
constexpr uint32_t StuckSampler = 0x544f5543;
RTC_NOINIT_ATTR uint32_t inhibitCapture;
bool samplerDisabled = false;

void IRAM_ATTR touchInterrupt() {
#if defined(NIVEA_AUTO_PM)
    if (wakeArmed) gpio_ll_set_intr_type(&GPIO, touchPin, touchEdge);
#endif
    touchPending.store(true, std::memory_order_relaxed);
    auto target = receiver.load(std::memory_order_acquire);
    wakeFromISR(target ? target : LoopWake::owner);
}

bool sampleTouch(InputEvent &event, uint32_t now);
void collectTouch(void *) {
    TickType_t wait = portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        wait = portMAX_DELAY;
        if (!receiver.load() || !xSemaphoreTake(token, 0)) continue;
        // The loop task cannot resume Wire/RTC operations until it gets the
        // token back. Never touch the display, storage or page model here.
        if (receiver.load()) {
            InputEvent event;
            const auto now = millis();
            if (sampleTouch(event, now)) {
                const auto &p = event.points[0];
                captured.sample(event.count, p.x, p.y, now);
            }
            if (wasTouched) wait = pdMS_TO_TICKS(PollIntervalMs);
        }
        xSemaphoreGive(token);
    }
}
}

bool Input::begin(TwoWire &wire, bool busReady, int width, int height)
{
    if (esp_reset_reason() == ESP_RST_POWERON) inhibitCapture = 0;
    samplerDisabled = inhibitCapture == StuckSampler;
    if (samplerDisabled) Serial.println("[INPUT] Capture disabled after I2C timeout");
    rtc_gpio_deinit(gpio_num_t(BUTTON_1));
    pinMode(BUTTON_1, INPUT_PULLUP);
    button.reset(digitalRead(BUTTON_1) == LOW, millis());
    attachInterrupt(digitalPinToInterrupt(BUTTON_1), buttonEdge, CHANGE);

    if (!busReady) {
        Serial.println("[INPUT] GT911 unavailable (I2C initialization failed)");
        return false;
    }

    touch.setPins(-1, TOUCH_INT);
    TouchPort port{wire};
    touchAddress = TouchPower::wake(port);
    touchReady = touchAddress != 0;
    if (!touchReady) {
        pinMode(TOUCH_INT, INPUT);
        Serial.println("[INPUT] GT911 unavailable");
        return false;
    }

    touch.setMaxCoordinates(width, height);
    touch.setSwapXY(true);
    touch.setMirrorXY(false, true);
    const uint8_t irqMode = touch.getInterruptMode();
#if defined(NIVEA_AUTO_PM)
    touchEdge = irqMode == 0 || irqMode == 3 ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE;
#endif
    pinMode(TOUCH_INT, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(TOUCH_INT), touchInterrupt,
                    irqMode == 0 || irqMode == 3 ? RISING : FALLING);
    touchPending = true;
    Serial.printf("[INPUT] GT911 IRQ pin=IO%d mode=%u\n", TOUCH_INT, unsigned(irqMode));
    Serial.printf("[INPUT] GT911 ready at 0x%02X; IO%d configured\n", touchAddress, BUTTON_1);
    return true;
}

bool Input::poll(InputEvent &event)
{
    const auto action = pollButton();
    if (action != PowerButton::None) {
        captured = TouchCapture{};
        event = InputEvent{};
        event.kind = action == PowerButton::Shutdown ? InputKind::Shutdown : InputKind::UserPressed;
        return true;
    }

    const uint32_t now = millis();
    if (captured.take(now, event.completed)) {
        event.kind = InputKind::CapturedGesture;
        return true;
    }
    return sampleTouch(event, now);
}

namespace {
bool sampleTouch(InputEvent &event, uint32_t now) {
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
}

bool Input::beginCapture(const GestureReader &reader) {
    if (!touchReady || samplerDisabled) return false;
    if (!sampler) {
        // Allocate once, after the first frame has reserved both EPD stacks.
        // Core 0 avoids preempting the synchronous clear on the loop core.
        token = xSemaphoreCreateBinaryStatic(&tokenStorage);
        if (!token || xTaskCreatePinnedToCore(collectTouch, "gt911-epd", 4096,
                                              nullptr, 2, &sampler, 0) != pdPASS) {
            samplerDisabled = true;
            Serial.println("[INPUT] Using foreground touch only");
            return false;
        }
    }
    captured.begin(reader);
    xSemaphoreGive(token);
    receiver.store(sampler);
    // Cover IRQ before handoff and an already active drag.
    xTaskNotifyGive(sampler);
    return true;
}

void Input::endCapture(GestureReader &reader, bool sameView, bool safeTap) {
    receiver.store(nullptr);
    // A read takes a handful of Wire transactions (50 ms default timeout).
    // Do not reuse the shared bus if an unresponsive worker still owns it.
    if (xSemaphoreTake(token, pdMS_TO_TICKS(1000)) != pdTRUE) {
        inhibitCapture = StuckSampler;
        esp_restart();
    }
    const bool keyIdle = !keyPending() &&
                         digitalRead(BUTTON_1) != LOW;
    captured.finish(reader, sameView && keyIdle, safeTap);
}

uint32_t Input::nextWaitMs(uint32_t now) {
    if (captured.pending() || keyPending() || touchPending.load()) return 0;
#if defined(NIVEA_AUTO_PM)
    // Edge interrupt while awake, level wake in sleep. Only a healthy
    // idle line can borrow the mandatory <=1 s RTC visit for the backup
    // read. Pending IRQs, contact tracking and buttons keep their deadlines.
    if (touchReady && !wasTouched && pollIntervalMs > PollIntervalMs &&
        digitalRead(TOUCH_INT) != int(touchEdge == GPIO_INTR_POSEDGE))
        return button.nextWaitMs(now);
#endif
    const uint32_t fallback = touchReady
        ? Deadline::after(now, previousPoll, wasTouched ? PollIntervalMs : pollIntervalMs)
        : UINT32_MAX;
    return Deadline::sooner(button.nextWaitMs(now), fallback);
}

void Input::setLowPower(bool enabled)
{
    pollIntervalMs = enabled ? 250 : PollIntervalMs;
}

// Called after shutdown is committed. The 80 ms button-release guard follows
// this command, satisfying the >58 ms sleep-to-wake minimum even on a quick wake.
void Input::prepareDeepSleep()
{
    if (!touchReady) return;
    detachInterrupt(digitalPinToInterrupt(TOUCH_INT));
    touchPending = false;
    touchReady = false;
    TouchPort port{Services::bus()};
    bool retried;
    const bool ack = TouchPower::sleep(port, touchAddress, &retried);
    Serial.printf("[INPUT] GT911 sleep ack=%u retry=%u\n", unsigned(ack), unsigned(retried));
}

#if defined(NIVEA_AUTO_PM)
void Input::disarmLightWake() {
    gpio_wakeup_disable(keyPin);
    gpio_wakeup_disable(touchPin);
    gpio_set_intr_type(keyPin, GPIO_INTR_ANYEDGE);
    gpio_set_intr_type(touchPin, touchEdge);
    wakeArmed = false;
    // A level wake can precede the edge ISR during the handoff.
    if (digitalRead(TOUCH_INT) == int(touchEdge == GPIO_INTR_POSEDGE))
        touchPending.store(true);
}

bool Input::armLightWake() {
    if (!touchReady || wasTouched || receiver.load() ||
        button.nextWaitMs(millis()) != UINT32_MAX || keyPending() || touchPending.load())
        return false;
    const bool high = touchEdge == GPIO_INTR_POSEDGE;
    // Only arm from the inactive levels. GPIO47 is digital-only and must
    // use the normal light-sleep GPIO path, not the deep-sleep EXT0 API.
    if (digitalRead(BUTTON_1) == LOW || digitalRead(TOUCH_INT) == int(high))
        return false;
    wakeArmed = true;
    if (gpio_wakeup_enable(keyPin, GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        gpio_wakeup_enable(touchPin, high ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        keyPending() || touchPending.load() || digitalRead(BUTTON_1) == LOW ||
        digitalRead(TOUCH_INT) == int(high)) {
        disarmLightWake();
        return false;
    }
    return true;
}
#endif
