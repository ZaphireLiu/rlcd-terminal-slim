#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SDCARD_MOUNT_POINT "/sdcard"

/** 1-bit SDMMC 挂载到 SDCARD_MOUNT_POINT；失败返回原因（不格式化） */
esp_err_t sdcard_mount(void);

/** 读整个文本文件到 buf（末尾补 '\0'）；文件超过 buf_len-1 返回 ESP_ERR_INVALID_SIZE */
esp_err_t sdcard_read_text(const char *path, char *buf, size_t buf_len,
                           size_t *out_len);

/** 卸载；未挂载时是空操作 */
void sdcard_unmount(void);

#ifdef __cplusplus
}
#endif
