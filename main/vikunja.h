#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VK_TITLE_LEN 96
#define VK_MAX_TASKS 200

typedef struct {
    char     title[VK_TITLE_LEN];   /* UTF-8 */
    char     due_md[6];             /* "10-29" */
    char     due_hm[6];             /* "23:30"（00:00 表示只有日期） */
    time_t   due_epoch;             /* 用于排序/比较，UTC */
    uint32_t project_id;            /* 任务直接所属项目，0 = 未知 */
    uint8_t  priority;
    bool     done;
} vk_task_t;

typedef struct {
    vk_task_t *items;
    int        count;
    int        total;               /* 服务端匹配总数（v1 无信封时回退为 count） */
    int        capacity;
    bool       truncated;           /* 超出本地缓存上限 */
} vk_list_t;

esp_err_t vk_list_init(vk_list_t *list);
void      vk_list_free(vk_list_t *list);

/**
 * 拉取"所有有 due date 的任务"，按 due date 升序。
 * @param base   例如 https://vikunja.example.com（不带结尾斜杠）
 * @param token  API token（tk_...）
 * @param filter Vikunja filter 表达式，见 Kconfig APP_VIKUNJA_FILTER
 */
esp_err_t vk_fetch(vk_list_t *list, const char *base, const char *token,
                   const char *filter, char *err, size_t err_len);

/**
 * 轻量计数：只取一个任务（per_page=1），返回分页信封里的 total。
 * 用于"项目内所有未完成任务"的计数，不写任务列表。
 */
esp_err_t vk_count(const char *base, const char *token, const char *filter,
                   int *total, char *err, size_t err_len);

/**
 * 拉取匹配 filter 的所有任务的 project_id（包含没有 due date 的任务）。
 * 最多写入 max 个 ID；超过时 *truncated=true。*total 返回服务端 total。
 */
esp_err_t vk_fetch_project_ids(const char *base, const char *token,
                               const char *filter, uint32_t *out, int max,
                               int *out_count, int *total, bool *truncated,
                               char *err, size_t err_len);

#ifdef __cplusplus
}
#endif
