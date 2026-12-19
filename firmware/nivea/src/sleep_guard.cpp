#if defined(NIVEA_AUTO_PM)
#include <Arduino.h>
#include <HWCDC.h>
#include <esp_pm.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <epd_driver.h>
#include "input.h"
#include "loop_wake.h"
#include "sleep_guard.h"
#if NIVEA_POWER_TRACE
#include <hal/rtc_cntl_ll.h>
#include <soc/rtc.h>
#endif

#if !CONFIG_IDF_TARGET_ESP32S3 || !CONFIG_PM_ENABLE || !CONFIG_PM_PROFILING || \
    !CONFIG_FREERTOS_USE_TICKLESS_IDLE || !CONFIG_BT_CTRL_MODEM_SLEEP || \
    !CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL || !CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP || \
    CONFIG_BT_CTRL_SLEEP_MODE_EFF != 1 || CONFIG_PM_DFS_INIT_AUTO
#error Build the isolated H716 PM profile with its matching IDF libraries
#endif

namespace {
esp_pm_lock_handle_t awake = nullptr, fast = nullptr;
bool configured = false, fastHeld = false, deep = false;
bool interactive = false;
uint32_t allowed = 0, usbBlocked = 0, inputBlocked = 0, supplyBlocked = 0;
// IDF serializes vApplicationSleep under s_switch_lock. Read only with
// NO_LIGHT_SLEEP held after return to loopTask.
volatile uint32_t slept = 0, rejected = 0;
#if NIVEA_POWER_TRACE
volatile uint64_t sleptUs = 0;
volatile uint32_t causes[4]{}, durations[5]{}, longestUs = 0;
uint32_t notified = 0, deadlines = 0, yields = 0;

void trace() {
    Serial.printf("[WAKE] timer=%u gpio=%u bt=%u other_or_mixed=%u notify=%u timeout=%u yield=%u\n",
                  causes[0], causes[1], causes[2], causes[3], notified, deadlines, yields);
    Serial.printf("[WAKE] us_max=%u ms_bins_10_50_150_250=%u,%u,%u,%u,%u\n",
                  longestUs, durations[0], durations[1], durations[2], durations[3], durations[4]);
}
#endif

void discardLocks() {
    if (fast) esp_pm_lock_delete(fast);
    if (awake) esp_pm_lock_delete(awake);
    fast = awake = nullptr;
}

struct Platform {
    bool idle() const { return configured && !fastHeld && !interactive && !deep; }
    bool usb() const {
        if (!HWCDC::isPlugged()) return false;
        ++usbBlocked;
        return true;
    }
    bool supply() const {
        if (!epd_supply_enabled()) return false;
        ++supplyBlocked;
        return true;
    }
    bool arm() const {
        if (Input::armLightWake()) return true;
        ++inputBlocked;
        return false;
    }
    void disarm() const { Input::disarmLightWake(); }
    bool allow() const {
        if (esp_pm_lock_release(awake) != ESP_OK) return false;
        ++allowed;
        return true;
    }
    void prevent() const {
        // Broken lock invariants must not allow display or I2C work to run.
        ESP_ERROR_CHECK(esp_pm_lock_acquire(awake));
    }
    void block(uint32_t ms) const {
#if NIVEA_POWER_TRACE
        if (LoopWake::wait(ms)) ++notified;
        else if (ms) ++deadlines;
        else ++yields;
#else
        LoopWake::wait(ms);
#endif
    }
};
}

// Instrument the SDK call, never request sleep directly. IDF owns its
// deadline, tick compensation, cross-core exclusion and wake scheduling.
extern "C" esp_err_t __real_esp_light_sleep_start(void);
extern "C" esp_err_t IRAM_ATTR __wrap_esp_light_sleep_start(void) {
#if NIVEA_POWER_TRACE
    const int64_t start = esp_timer_get_time();
#endif
    const auto status = __real_esp_light_sleep_start();
    if (status == ESP_OK) {
#if NIVEA_POWER_TRACE
        // Only raw registers + DRAM in this path. A TIMER may be either
        // the BT controller pre-wake esp_timer or an application deadline.
        const uint32_t us = uint32_t(esp_timer_get_time() - start);
        const uint32_t raw = rtc_cntl_ll_get_wakeup_cause();
        ++causes[raw == RTC_TIMER_TRIG_EN ? 0 : raw == RTC_GPIO_TRIG_EN ? 1 :
                 raw == RTC_BT_TRIG_EN ? 2 : 3];
        ++durations[us < 10000 ? 0 : us < 50000 ? 1 : us < 150000 ? 2 : us < 250000 ? 3 : 4];
        if (us > longestUs) longestUs = us;
        sleptUs += us;
#endif
        ++slept;
    } else {
        ++rejected;
    }
    return status;
}

void AutoSleep::begin() {
    // PM_DFS_INIT_AUTO stays off, keeping both cores at their startup
    // frequency until all prerequisites have succeeded.
    if (esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "nivea_io", &awake) != ESP_OK ||
        esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "nivea_epd", &fast) != ESP_OK ||
        esp_pm_lock_acquire(awake) != ESP_OK) {
        discardLocks();
        Serial.println("[PM] lock setup failed; fixed clock");
        return;
    }
    const esp_pm_config_esp32s3_t pm{240, 80, true};
    if (esp_sleep_enable_gpio_wakeup() != ESP_OK || esp_pm_configure(&pm) != ESP_OK) {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
        esp_pm_lock_release(awake);
        discardLocks();
        Serial.println("[PM] wake/PM setup failed; fixed clock");
        return;
    }
    configured = true;
    Serial.println("[PM] automatic 80..240 MHz, idle waits only, USB SOF inhibits sleep");
}

bool AutoSleep::requestFast(bool high) {
    // With DFS the RTOS may already hold MAX on either core. The application
    // still needs its own non-recursive lease across the whole EPD operation.
    if (!configured) return !high || getCpuFrequencyMhz() == 240;
    if (high != fastHeld) {
        if ((high ? esp_pm_lock_acquire(fast) : esp_pm_lock_release(fast)) != ESP_OK)
            return false;
        fastHeld = high;
    }
    return !high || getCpuFrequencyMhz() == 240;
}

void AutoSleep::setInteractive(bool active) { interactive = active; }

void AutoSleep::waitForWork(uint32_t ms) {
#if NIVEA_POWER_TRACE
    // Report accumulated on-battery calls once after the host reopens CDC.
    // Never sample or print from an idle hook. No additional wake deadline.
    static uint32_t reported = 0;
    if (slept != reported && HWCDC::isPlugged() && Serial) {
        reported = slept;
        Serial.printf("[PM] resumed slept=%u sleep_call_us=%llu rejected=%u t_ms=%llu\n",
                      unsigned(slept), uint64_t(sleptUs), unsigned(rejected),
                      uint64_t(esp_timer_get_time() / 1000));
        AutoSleep::report();
    }
#endif
    Platform p;
    wait(p, ms);
}

void AutoSleep::shutdown() {
    deep = true; // called with the awake lock held, after Focus checkpoint
    if (!configured) return;
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    // IDF 4.4.7 vApplicationSleep leaves its timer trigger in s_config.
    // Do not let that last short deadline wake manual Deep Sleep or clear EXT0.
    if (slept || rejected) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
}

void AutoSleep::report() {
#if NIVEA_POWER_TRACE
    if (!HWCDC::isPlugged() || !Serial) return;
    trace();
    Serial.printf("[PM] auto=%u waits=%u usb_blocked=%u slept=%u sleep_call_us=%llu rejected=%u\n",
                  unsigned(configured), unsigned(allowed), unsigned(usbBlocked), unsigned(slept),
                  uint64_t(sleptUs), unsigned(rejected));
    Serial.printf("[PM] veto_input=%u veto_supply=%u\n", unsigned(inputBlocked), unsigned(supplyBlocked));
    // IDF's mode totals are distinct from measured successful sleep calls.
    // Send its profiler only to an attached monitor. Do no work in idle hooks.
    if (!configured) return;
    auto write = [](void *, const char *data, _READ_WRITE_BUFSIZE_TYPE len) -> int {
        return int(Serial.write(reinterpret_cast<const uint8_t *>(data), len));
    };
    FILE *port = funopen(nullptr, nullptr, write, nullptr, nullptr);
    if (port) {
        esp_pm_dump_locks(port);
        fclose(port);
    }
#endif
}
#endif
