// Replay the existing 30 min workload through the actual shift register and ADC code.
// QP5 times are derived from pin transitions and injected timestamps, not current.
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#define CONFIG_IDF_TARGET_ESP32S3 1
#define LILYGO_T5_EPD47_S3 1
#define IRAM_ATTR
#define GPIO_MODE_OUTPUT 1
using gpio_num_t = unsigned;
enum { GPIO_NUM_0, GPIO_NUM_1, GPIO_NUM_2, GPIO_NUM_3, GPIO_NUM_4, GPIO_NUM_5,
       GPIO_NUM_6, GPIO_NUM_7, GPIO_NUM_8, GPIO_NUM_12 = 12, GPIO_NUM_13,
       GPIO_NUM_38 = 38, GPIO_NUM_40 = 40, GPIO_NUM_41 };
static unsigned outputs;
static void gpio_set_direction(unsigned pin, int) { outputs |= 1u << pin; }
static uint32_t cycles;
#define XTHAL_GET_CCOUNT() (cycles += 240)
static int64_t now;
static int64_t esp_timer_get_time() { return now; }
static uint64_t enabledAt, dwell;
static uint8_t reg, bits;
static bool dataBit;
constexpr unsigned powerMask = 1 << 5;
struct Pin {
    bool high;
    void operator=(unsigned mask) const {
        if (mask & (1 | 1u << 12 | 1u << 13)) assert(outputs & mask);
        if (mask == 1u << 13) dataBit = high;
        if (high && mask == 1u << 12) bits = uint8_t(bits << 1 | unsigned(dataBit));
        if (!high || mask != 1u) return;
        if ((bits ^ reg) & powerMask) {
            if (bits & powerMask) enabledAt = now;
            else dwell += now - enabledAt;
        }
        reg = bits;
    }
};
static struct { Pin out_w1ts{true}, out_w1tc{false}; } GPIO;
#include "epd_driver.h"
#include "ed047tc1.c"
void i2s_bus_init(i2s_bus_config *) {}
void rmt_pulse_init(gpio_num_t) {}
void i2s_switch_buffer() {}
volatile uint8_t *i2s_get_current_buffer() { return nullptr; }
bool i2s_is_busy() { return false; }
void i2s_start_line_output() {}
void pulse_ckv_us(uint16_t,uint16_t,bool) {}
void pulse_ckv_ticks(uint16_t,uint16_t,bool) {}

struct esp_adc_cal_characteristics_t {};
enum { ESP_OK, ESP_ADC_CAL_VAL_EFUSE_TP_FIT, ADC2_CHANNEL_3, ADC_ATTEN_DB_12, ADC_WIDTH_BIT_12,
       ADC_UNIT_2, ADC2_CHANNEL_3_GPIO_NUM = 14 };
static unsigned conversions, failAt;
static void delay(unsigned ms) { now += ms * 1000; }
static int esp_adc_cal_check_efuse(int) { return ESP_OK; }
static int adc2_config_channel_atten(int,int) { return ESP_OK; }
static int esp_adc_cal_characterize(int,int,int,int,esp_adc_cal_characteristics_t*) {
    return ESP_ADC_CAL_VAL_EFUSE_TP_FIT;
}
static int adc2_get_raw(int, int, int *out) {
    assert((reg & powerMask) != 0 && !(reg & 0xC0));
    *out = 1900;
    return ++conversions == failAt ? -1 : ESP_OK;
}
static int esp_adc_cal_raw_to_voltage(int n, esp_adc_cal_characteristics_t*) { return n; }
#include "battery.cpp"

static void checkIdle() {
#ifdef NIVEA_LEGACY_SUPPLY
    assert(reg & powerMask);
#else
    assert(!reg && !epd_supply_enabled() && epd_supply_on_us() == dwell);
#endif
}
static void frame(unsigned ms) {
    epd_poweron();
    assert((reg & 0x30) == 0x30);
    epd_start_frame();
    assert((reg & 0xf0) == 0xf0);
    now += ms * 1000;
    epd_end_frame();
    epd_poweroff();
    checkIdle();
}
int main() {
#ifndef NIVEA_LEGACY_SUPPLY
    assert(Battery::sample().percent == -1 && !reg);
    reg = powerMask; // external control latch retained after an interrupted drive
    epd_supply_init();
    checkIdle();
#endif
    epd_base_init(960);
    checkIdle();
    for (int minute=0; minute<30; ++minute) {
        now = int64_t(minute) * 60000000;
        // Keep each injected ADC sample clear of a coincident frame.
        if (minute == 15) frame(1949);
        if (minute == 15) now += 1500000;
        assert(Battery::sample().mv == 3800);
        checkIdle();
        if (minute == 0) frame(1949);
        now = int64_t(minute) * 60000000 + 15000000;
        frame(681);
    }
    now = 1800000000;
    epd_poweroff_all();
    std::printf("MODEL 30min 2 full 30 partial 30 ADC, QP5 ON %llu us\n",
                (unsigned long long)dwell);
#ifdef NIVEA_LEGACY_SUPPLY
    assert(dwell == 1800000000);
#else
    assert(dwell == 1000ull*(2*1949 + 30*681 + 30*32));
    assert(epd_supply_on_us() == dwell);
    now += 1ll << 33;
    for (unsigned i=1; i<=12; ++i) {
        conversions=0; failAt=i;
        assert(Battery::sample().percent == -1);
        checkIdle();
    }
    epd_poweron();
    now += 100;
    assert(epd_supply_on_us() == dwell + 100);
    assert(Battery::sample().percent == -1 && epd_supply_enabled());
    epd_poweroff(); // returned draw error, no frames consumed
    checkIdle();
    epd_poweroff_all();
    checkIdle();
    frame(681);
    epd_poweron();
    epd_supply_init();
    checkIdle();
#endif
    std::puts("PASS H716 shift register, ADC sampling, supply command timeline");
}
