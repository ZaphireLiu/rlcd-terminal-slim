/*
 * 仅供调试/远程验证的串口入口；正式固件默认关闭。
 * 打开方式：menuconfig → Debug → Enable serial provisioning commands，
 * 或在本机 sdkconfig 里设 CONFIG_APP_DEBUG_SERIAL=y。
 */
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config_json.h"
#include "config_store.h"
#include "debug_serial.h"

#if CONFIG_APP_DEBUG_SERIAL
static const char *TAG = "dbgserial";
#endif

#if CONFIG_APP_DEBUG_SERIAL && CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG

#include <stdio.h>

#define DBG_LINE_MAX 4096

static void read_line_blocking(char *buf, size_t cap)
{
    if (!fgets(buf, (int)cap, stdin)) {
        vTaskDelay(pdMS_TO_TICKS(100));
        buf[0] = '\0';
        return;
    }
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }
}

static void json_paste(void)
{
    static char body[8192];
    static char chunk[256];
    size_t n = 0;
    bool overflow = false;

    ESP_LOGW(TAG, "json paste mode: 逐行发送 JSON，最后发 EOF");
    for (;;) {
        read_line_blocking(chunk, sizeof(chunk));
        if (!chunk[0]) {
            continue;
        }
        if (strcmp(chunk, "EOF") == 0) {
            break;
        }
        const size_t l = strlen(chunk);
        if (n + l >= sizeof(body)) {
            overflow = true;
            continue;
        }
        memcpy(body + n, chunk, l);
        n += l;
    }
    body[n] = '\0';
    if (overflow) {
        ESP_LOGE(TAG, "json paste too large");
        return;
    }

    static app_config_t cfg;
    static config_json_result_t res;
    memset(&res, 0, sizeof(res));
    if (config_json_parse(body, &cfg, &res) == 0) {
        if (config_store_save(&cfg) == ESP_OK) {
            ESP_LOGI(TAG, "config imported, rebooting");
            vTaskDelay(pdMS_TO_TICKS(300));
            esp_restart();
        }
        ESP_LOGE(TAG, "config save failed");
    } else {
        ESP_LOGE(TAG, "config rejected: %s", res.msg);
    }
}

static void handle_line(const char *line)
{
    if (strcmp(line, "reset") == 0) {
        ESP_LOGW(TAG, "command: reset");
        config_store_reset();
        esp_restart();
    } else if (strcmp(line, "ap") == 0) {
        ESP_LOGW(TAG, "command: ap");
        config_store_set_provisioning(true);
        esp_restart();
    } else if (strcmp(line, "sta") == 0) {
        ESP_LOGW(TAG, "command: sta");
        config_store_set_provisioning(false);
        esp_restart();
    } else if (strcmp(line, "json") == 0) {
        json_paste();
    } else if (strncmp(line, "json ", 5) == 0) {
        app_config_t cfg;
        config_json_result_t res = { 0 };
        if (config_json_parse(line + 5, &cfg, &res) == 0) {
            if (config_store_save(&cfg) == ESP_OK) {
                ESP_LOGI(TAG, "config imported, rebooting");
                vTaskDelay(pdMS_TO_TICKS(300));
                esp_restart();
            }
            ESP_LOGE(TAG, "config save failed");
        } else {
            ESP_LOGE(TAG, "config rejected: %s", res.msg);
        }
    } else if (line[0]) {
        ESP_LOGW(TAG, "unknown command (reset/ap/sta/json)");
    }
}

static void debug_task(void *arg)
{
    (void)arg;
    static char line[DBG_LINE_MAX];
    for (;;) {
        read_line_blocking(line, sizeof(line));
        if (line[0]) {
            handle_line(line);
        }
    }
}

#endif

void debug_serial_boot(void)
{
#if CONFIG_APP_DEBUG_SERIAL && CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    ESP_LOGW(TAG, "debug commands enabled: reset / ap / sta / json {...}");
    xTaskCreate(debug_task, "dbgserial", 12288, NULL, 3, NULL);
#elif CONFIG_APP_DEBUG_SERIAL
    ESP_LOGW(TAG, "CONFIG_APP_DEBUG_SERIAL 需要 USB Serial/JTAG 控制台");
#endif
}
