#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RLCD_W 400
#define RLCD_H 300

/**
 * ST7305 4.2 寸全反射屏（300x400 物理，横屏 400x300）
 * 管脚取自微雪 ESP32-S3-RLCD-4.2 官方示例：
 *   MOSI=12 SCK=11 DC=5 CS=40 RST=41 TE=6
 */
esp_err_t rlcd_init(void);

/** 把行优先 1bpp 画布（1=白）转换并整屏刷新 */
void rlcd_blit(const uint8_t *canvas);

/** 整屏填充：white=true 全白，false 全黑 */
void rlcd_fill(bool white);

#ifdef __cplusplus
}
#endif
