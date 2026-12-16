#pragma once

#include <stdbool.h>
#include <time.h>
#include "app_config.h"
#include "vikunja.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_MODE_LIST = 0,   /* 任务列表 */
    UI_MODE_MESSAGE,    /* 整屏提示：启动、连接、错误 */
} ui_mode_t;

typedef struct {
    ui_mode_t        mode;
    const vk_list_t *list;
    bool             time_ok;
    const char      *ip;
    const char      *status;      /* 底部状态行，失败时显示错误 */
    time_t           updated_at;
    bool             stale;       /* 本次刷新失败，画面是旧数据 */
    int              page;        /* 当前页，从 0 开始 */
    const app_config_t *cfg;      /* 保留给后续配置相关渲染；可为 NULL */
    const char      *banner;      /* 单行横幅（ntfy），为空则任务区多显示一行 */
    const char      *weather;     /* 底栏右侧信息位，为空则不显示 */
    bool             offline;     /* USB 模式下 PC agent 离线：右侧覆盖显示 PC 离线 */
    bool             refreshing;  /* 手动刷新进行中：底栏右侧显示“刷新中” */

    /* 电池图标：level < 0 未知，0 空电，1..4 格；warning 时显示低电叹号。
     * battery_always=false 时仅 1 格/空/低电显示，2..4 格隐藏。 */
    int              battery_level;
    bool             battery_warning;
    bool             battery_always;

    /* 项目切换：project_count > 0 时启用，project_name 可为 NULL 表示不启用 */
    const char      *project_name;
    bool             project_all;     /* true = 所有项目页 */
    int              project_index;   /* 从 0 开始 */
    int              project_count;
    int              total_undone;    /* 项目内所有未完成数；<0 表示未知 */

    /* 仅 UI_MODE_MESSAGE 使用；ui_render_message() 临时填充 */
    const char      *title;
    const char      *lines[3];
} ui_state_t;

/** 有 ntfy 横幅时每页任务行数；无横幅时占用横幅空位多显示一行 */
#define UI_ROWS 9
#define UI_ROWS_NO_BANNER 10

/** 当前界面每页可显示的任务行数 */
int ui_rows_per_page(const ui_state_t *st);

/** 按指定行数计算页数 */
int ui_page_count(const vk_list_t *list, int rows);

/** 按 st->mode 分发渲染 */
void ui_render(const ui_state_t *st);

/** 整屏提示页：一行大标题 + 若干说明行 */
void ui_render_message(const char *title, const char *l1, const char *l2, const char *l3);

#ifdef __cplusplus
}
#endif
