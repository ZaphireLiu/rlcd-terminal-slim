#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 WiFi STA 并连接，timeout_s 内没拿到 IP 则返回错误 */
esp_err_t net_wifi_connect(const char *ssid, const char *password, int timeout_s);

bool        net_wifi_connected(void);
const char *net_ip_str(void);

/** 取一次"WiFi 重新拿到 IP"事件（读到即清零），用于触发立即刷新 */
bool        net_take_reconnect_event(void);

/** 启动 SNTP 并等待时间同步（返回 0 表示失败） */
esp_err_t net_time_sync(int timeout_s);
bool      net_time_valid(void);

#ifdef __cplusplus
}
#endif
