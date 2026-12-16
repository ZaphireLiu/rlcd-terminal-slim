/*
 * 电池电压检测：GPIO4 / ADC1_CH3，板上 200 kΩ / 100 kΩ 1/3 分压。
 * 12 dB 衰减 + curve fitting 校准；每轮多次采样取平均，再经 EMA 平滑。
 */
#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

#include "batt.h"
#include "batt_logic.h"

static const char *TAG = "batt";

#define BATT_ADC_UNIT       ADC_UNIT_1
#define BATT_ADC_CHANNEL    ADC_CHANNEL_3
#define BATT_SAMPLES        16
#define BATT_SAMPLE_GAP_MS  1
#define BATT_DIVIDER        3

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t         s_cali;
static bool                      s_calibrated;
static int                       s_voltage_mv = -1;
static int                       s_level = -1;
static bool                      s_warning;

esp_err_t batt_init(void)
{
    if (s_unit) {
        return ESP_OK;
    }

    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BATT_ADC_UNIT,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_unit);
    if (err != ESP_OK) {
        s_unit = NULL;
        ESP_LOGW(TAG, "adc init failed: %s", esp_err_to_name(err));
        return err;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    err = adc_oneshot_config_channel(s_unit, BATT_ADC_CHANNEL, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "adc channel config failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_unit);
        s_unit = NULL;
        return err;
    }

    adc_cali_curve_fitting_config_t cal_cfg = {
        .unit_id  = BATT_ADC_UNIT,
        .chan     = BATT_ADC_CHANNEL,
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_cali_create_scheme_curve_fitting(&cal_cfg, &s_cali) == ESP_OK) {
        s_calibrated = true;
    } else {
        s_calibrated = false;
        s_cali = NULL;
        ESP_LOGW(TAG, "adc calibration unavailable, using linear fallback");
    }
    return ESP_OK;
}

bool batt_update(void)
{
    if (!s_unit) {
        return false;
    }

    int sum = 0;
    int n = 0;
    for (int i = 0; i < BATT_SAMPLES; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_unit, BATT_ADC_CHANNEL, &raw) == ESP_OK) {
            sum += raw;
            n++;
        }
        if (i < BATT_SAMPLES - 1) {
            vTaskDelay(pdMS_TO_TICKS(BATT_SAMPLE_GAP_MS));
        }
    }
    if (n == 0) {
        ESP_LOGW(TAG, "adc read failed");
        return false;
    }

    const int raw_avg = (sum + n / 2) / n;
    int pin_mv = 0;
    if (!s_calibrated ||
        adc_cali_raw_to_voltage(s_cali, raw_avg, &pin_mv) != ESP_OK) {
        pin_mv = raw_avg * 3100 / 4095;
    }
    const int mv = pin_mv * BATT_DIVIDER;

    s_voltage_mv = batt_logic_ema(s_voltage_mv, mv);

    int level = 0;
    bool warning = false;
    batt_logic_classify(s_voltage_mv, &level, &warning);
    const bool changed = (level != s_level || warning != s_warning);
    s_level = level;
    s_warning = warning;

    if (changed) {
        ESP_LOGI(TAG, "raw=%d pin=%dmV bat=%d mV (filtered %d mV) level=%d warn=%d",
                 raw_avg, pin_mv, mv, s_voltage_mv, level, (int)warning);
    } else {
        ESP_LOGD(TAG, "raw=%d pin=%dmV bat=%d mV (filtered %d mV) level=%d warn=%d",
                 raw_avg, pin_mv, mv, s_voltage_mv, level, (int)warning);
    }
    return changed;
}

int batt_level(void)
{
    return s_level;
}

bool batt_warning(void)
{
    return s_warning;
}

int batt_voltage_mv(void)
{
    return s_voltage_mv;
}
