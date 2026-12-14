#pragma once

#include <stdbool.h>

#include "esp_err.h"

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 从 NVS 读取已保存的配置；不存在或损坏时 found=false */
esp_err_t config_store_load(app_config_t *cfg, bool *found);

/** 整份写入 NVS（成功后会清除 provisioning 标志） */
esp_err_t config_store_save(const app_config_t *cfg);

/** 清除配置并把设备标记为“需要配网” */
esp_err_t config_store_reset(void);

#define CFG_PROV_NONE         0   /* 正常 */
#define CFG_PROV_FORCED       1   /* 按住 KEY 重置 / 无可用配置，直接进 AP */
#define CFG_PROV_WIFI_FAILED  2   /* WiFi 失败：下次启动先重试一次 STA，再进 AP */

/** 配网标志的原因（0/1/2） */
uint8_t config_store_provisioning_reason(void);
esp_err_t config_store_set_provisioning_reason(uint8_t reason);

/** 是否处于需要配网的状态（reason != 0） */
bool config_store_provisioning(void);
esp_err_t config_store_set_provisioning(bool on);

#ifdef __cplusplus
}
#endif
