#include "battery.h"
#include <Arduino.h>
#include <driver/adc.h>
#include <esp_adc_cal.h>
#include <soc/adc_channel.h>
#include <epd_driver.h>

Battery::Reading Battery::sample() {
    static_assert(BATT_PIN == ADC2_CHANNEL_3_GPIO_NUM, "H716 BAT_ADC pin");
    constexpr auto channel = ADC2_CHANNEL_3;
    constexpr auto attenuation = ADC_ATTEN_DB_12;
    esp_adc_cal_characteristics_t cal{};
    if (esp_adc_cal_check_efuse(ESP_ADC_CAL_VAL_EFUSE_TP_FIT) != ESP_OK ||
        adc2_config_channel_atten(channel, attenuation) != ESP_OK ||
        esp_adc_cal_characterize(ADC_UNIT_2, attenuation, ADC_WIDTH_BIT_12, 0, &cal)
            != ESP_ADC_CAL_VAL_EFUSE_TP_FIT)
        return {};
    if (!epd_supply_for_battery()) return {};
    struct ReleaseRail {
        ~ReleaseRail() { epd_poweroff_all(); }
    } releaseRail;
    // Allow the divider to settle and discard the first conversion.
    delay(10);
    int samples[11], raw;
    if (adc2_get_raw(channel, ADC_WIDTH_BIT_12, &raw) != ESP_OK) return {};
    for (auto &mv : samples) {
        delay(2);
        if (adc2_get_raw(channel, ADC_WIDTH_BIT_12, &raw) != ESP_OK || raw <= 0 || raw >= 4095)
            return {};
        mv = esp_adc_cal_raw_to_voltage(raw, &cal);
        if (mv < 1000 || mv > 2300) return {};
    }
    return filter(samples);
}
