/*
 * SD 卡：1-bit SDMMC，只做「挂载 → 读 SETTINGS.INI → 立刻卸载」。
 * 全程只读，不创建/修改卡上内容，掉电不会写坏 FAT。
 */
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#include "sdcard.h"

static const char *TAG = "sd";

static sdmmc_card_t *s_card;

esp_err_t sdcard_mount(void)
{
    if (s_card) {
        return ESP_OK;
    }

    const esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files              = 2,
        .allocation_unit_size   = 4096,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags = SDMMC_HOST_FLAG_1BIT;
    host.slot  = SDMMC_HOST_SLOT_1;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk   = GPIO_NUM_38;
    slot.cmd   = GPIO_NUM_21;
    slot.d0    = GPIO_NUM_39;

    const esp_err_t err =
        esp_vfs_fat_sdmmc_mount(SDCARD_MOUNT_POINT, &host, &slot, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        ESP_LOGW(TAG, "mount failed (%s): 卡未插入，或不是 FAT32",
                 esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "mounted %s", SDCARD_MOUNT_POINT);
    return ESP_OK;
}

esp_err_t sdcard_read_text(const char *path, char *buf, size_t buf_len,
                           size_t *out_len)
{
    if (!path || !buf || buf_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *f = fopen(path, "r");
    if (!f) {
        ESP_LOGW(TAG, "%s not found", path);
        return ESP_ERR_NOT_FOUND;
    }

    const size_t n = fread(buf, 1, buf_len - 1, f);
    const bool   more = (fgetc(f) != EOF);
    fclose(f);

    if (more) {
        ESP_LOGW(TAG, "%s 超过 %u 字节，已忽略", path, (unsigned)(buf_len - 1));
        buf[0] = '\0';
        return ESP_ERR_INVALID_SIZE;
    }

    buf[n] = '\0';
    if (out_len) {
        *out_len = n;
    }
    return ESP_OK;
}

void sdcard_unmount(void)
{
    if (!s_card) {
        return;
    }
    esp_vfs_fat_sdcard_unmount(SDCARD_MOUNT_POINT, s_card);
    s_card = NULL;
    ESP_LOGI(TAG, "unmounted");
}
