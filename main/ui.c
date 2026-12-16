#include <stdio.h>
#include <string.h>
#include <time.h>
#include "sdkconfig.h"
#include "canvas.h"
#include "rlcd.h"
#include "ui.h"

#define HEADER_H   26
#define ROW_Y0     30
#define ROW_H      24
#define COL_MARK   6
#define COL_DATE   24
#define COL_TITLE  80
#define FOOTER_Y   (CV_H - 22)

static const char *WD[] = { "日", "一", "二", "三", "四", "五", "六" };

#define BATT_ICON_W 26
#define BATT_ICON_H 12
#define BATT_GAP    8

/* 表头为黑底白字，电池图标同样用白色绘制 */
static void battery_icon(int x, int y, int level, bool warning)
{
    cv_frame(x, y, 23, BATT_ICON_H, true);
    cv_fill_rect(x + 23, y + 3, 3, 6, true);
    if (warning) {
        cv_fill_rect(x + 11, y + 2, 2, 5, true);   /* 感叹号长边 */
        cv_fill_rect(x + 11, y + 8, 2, 2, true);   /* 感叹号点 */
    } else {
        for (int i = 0; i < level && i < 4; i++) {
            cv_fill_rect(x + 2 + i * 5, y + 2, 4, 8, true);
        }
    }
}

static void header(const ui_state_t *st)
{
    cv_fill_rect(0, 0, CV_W, HEADER_H, false);

    char buf[64];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (now > 1700000000) {
        snprintf(buf, sizeof(buf), "%02d-%02d 周%s", tm.tm_mon + 1, tm.tm_mday, WD[tm.tm_wday]);
    } else {
        snprintf(buf, sizeof(buf), "--:--");
    }
    int date_w = cv_text_width(buf);
    int date_x = CV_W - 8 - date_w;
    int left_w = date_x - 8 - 10;
    const bool show_batt = st->battery_level >= 0 &&
                           (st->battery_always || st->battery_level <= 1);
    if (show_batt) {
        battery_icon(date_x - BATT_GAP - BATT_ICON_W, 7,
                     st->battery_level, st->battery_warning);
        left_w -= BATT_ICON_W + BATT_GAP;
    }

    if (st->project_name && st->project_name[0] && st->project_count > 0) {
        char suffix[32];
        snprintf(suffix, sizeof(suffix), " %d/%d",
                 st->project_index + 1, st->project_count);
        int suffix_w = cv_text_width(suffix);
        int name_max = left_w - suffix_w;
        if (name_max < 16) {
            name_max = 16;
        }
        int x = cv_text(8, 3, st->project_name, name_max, true);
        cv_text(x, 3, suffix, 0, true);
    } else {
        cv_text(8, 3, "待办", left_w, true);
    }

    cv_text(date_x, 3, buf, 0, true);

    cv_hline(0, HEADER_H, CV_W, false);
}

int ui_rows_per_page(const ui_state_t *st)
{
    return (st && st->banner && st->banner[0]) ? UI_ROWS
                                               : UI_ROWS_NO_BANNER;
}

int ui_page_count(const vk_list_t *list, int rows)
{
    if (!list || rows < 1) {
        return 1;
    }
    int pages = (list->count + rows - 1) / rows;
    return pages > 0 ? pages : 1;
}

/* 左侧状态行 + 右侧信息位（剩余宽度不够时截断右侧） */
static void footer_line(const char *left, const char *info)
{
    const int x0 = 6;
    const int total_w = CV_W - x0 * 2;
    const int left_w = cv_text_width(left);
    cv_text(x0, FOOTER_Y, left, total_w, false);

    if (!info || !info[0]) {
        return;
    }
    const int avail = total_w - left_w - 8;
    if (avail < 40) {
        return;
    }
    const int info_w = cv_text_width(info);
    if (info_w <= avail) {
        cv_text(CV_W - x0 - info_w, FOOTER_Y, info, 0, false);
    } else {
        cv_text(CV_W - x0 - avail, FOOTER_Y, info, avail, false);
    }
}

static void render_list(const ui_state_t *st)
{
    cv_clear(true);
    header(st);

    const vk_list_t *list = st->list;
    const int rows = ui_rows_per_page(st);
    int shown = 0;
    int skip = st->page * rows;
    int idx = 0;
    time_t now = st->time_ok ? time(NULL) : 0;
    if (now < 1700000000) {
        now = 0;
    }

    /* 今日到期的任务在日期列显示实际时间点（hh:mm），其余显示 MM-DD */
    char today[32] = "";
    if (now) {
        struct tm tm_today;
        localtime_r(&now, &tm_today);
        snprintf(today, sizeof(today), "%02d-%02d", tm_today.tm_mon + 1, tm_today.tm_mday);
    }

    /* 底栏计数：今日 = 今天到期且未逾期；逾期 = due_epoch < now（互斥） */
    int today_count = 0;
    int overdue_count = 0;
    if (now) {
        for (int i = 0; i < list->count; i++) {
            const vk_task_t *t = &list->items[i];
            if (t->done) {
                continue;
            }
            if (t->due_epoch < now) {
                overdue_count++;
            } else if (today[0] && strcmp(t->due_md, today) == 0) {
                today_count++;
            }
        }
    }

    for (int i = 0; i < list->count && shown < rows; i++) {
        const vk_task_t *t = &list->items[i];
        if (idx++ < skip) {
            continue;
        }
        const int y = ROW_Y0 + shown * ROW_H;
        const bool overdue = (!t->done && now && t->due_epoch < now);

        if (t->done) {
            cv_text(COL_MARK, y, "✓", 0, false);
        } else if (overdue) {
            cv_text(COL_MARK, y, "!", 0, false);
        } else {
            cv_fill_rect(COL_MARK + 4, y + 6, 5, 5, false);   /* 未开始的小方块 */
        }

        const char *date_col = t->due_md;
        if (today[0] && strcmp(t->due_md, today) == 0) {
            date_col = t->due_hm;
        }
        cv_text(COL_DATE, y, date_col, 0, false);

        if (t->done) {
            cv_text_strike(COL_TITLE, y, t->title, CV_W - COL_TITLE - 4, false);
        } else {
            cv_text(COL_TITLE, y, t->title, CV_W - COL_TITLE - 4, false);
        }

        /* 行分隔虚线 */
        if (shown < rows - 1) {
            for (int x = 0; x < CV_W; x += 4) {
                cv_pixel(x, y + ROW_H - 2, false);
            }
        }
        shown++;
    }

    if (!shown) {
        const char *empty = "暂无待办";
        if (st->stale && st->status) {
            /* 切换项目后拉取失败时列表为空，别把"加载失败"误报成"暂无待办" */
            empty = "加载失败";
        } else if (st->project_name && st->project_name[0] &&
                   st->project_count > 0 && !st->project_all) {
            empty = "该项目暂无待办";
        }
        int w = cv_text_width(empty);
        cv_text((CV_W - w) / 2, CV_H / 2 - 8, empty, 0, false);
    }

    /* ntfy 横幅：占第 9 行与底栏之间的空档，单行截断 */
    if (st->banner && st->banner[0]) {
        char line[sizeof("> ") + 127];
        snprintf(line, sizeof(line), "> %s", st->banner);
        cv_text(8, 248, line, CV_W - 16, false);
    }

    /* 底部状态：页码放最前，右侧为 M2 信息位 */
    cv_hline(0, FOOTER_Y - 6, CV_W, false);
    char buf[128];
    const int pages = ui_page_count(list, rows);
    const int total_due = (list->total >= list->count) ? list->total : list->count;
    if (st->stale && st->status) {
        snprintf(buf, sizeof(buf), "%s", st->status);
    } else if (st->total_undone >= 0) {
        if (now) {
            snprintf(buf, sizeof(buf), "%d/%d 共%d/%d 今日%d 逾期%d",
                     st->page + 1, pages, total_due, st->total_undone,
                     today_count, overdue_count);
        } else {
            snprintf(buf, sizeof(buf), "%d/%d 共%d/%d",
                     st->page + 1, pages, total_due, st->total_undone);
        }
    } else if (now) {
        snprintf(buf, sizeof(buf), "%d/%d 共%d 今日%d 逾期%d",
                 st->page + 1, pages, total_due, today_count, overdue_count);
    } else {
        snprintf(buf, sizeof(buf), "%d/%d 共%d",
                 st->page + 1, pages, total_due);
    }
    footer_line(buf, st->offline ? "PC 离线"
                                 : (st->refreshing ? "刷新中" : st->weather));

    rlcd_blit(cv_buffer());
}

static void render_message(const ui_state_t *st)
{
    cv_clear(true);
    cv_fill_rect(0, 0, CV_W, HEADER_H, false);
    cv_text(8, 3, "Vikunja 待办", 0, true);

    if (st->title) {
        cv_text(20, 70, st->title, CV_W - 40, false);
    }
    for (int i = 0; i < 3; i++) {
        if (st->lines[i]) {
            cv_text(20, 110 + i * 30, st->lines[i], CV_W - 40, false);
        }
    }
    rlcd_blit(cv_buffer());
}

void ui_render(const ui_state_t *st)
{
    if (st->mode == UI_MODE_MESSAGE) {
        render_message(st);
    } else {
        render_list(st);
    }
}

void ui_render_message(const char *title, const char *l1, const char *l2, const char *l3)
{
    const ui_state_t st = {
        .mode  = UI_MODE_MESSAGE,
        .title = title,
        .lines = { l1, l2, l3 },
    };
    ui_render(&st);
}
