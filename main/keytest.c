/*
 * 按键测试固件（Kconfig: CONFIG_APP_MODE_KEYTEST）
 *
 * 目的：把 BOOT(GPIO0) / KEY(GPIO18) 的原始电平行为显示在屏幕上，
 *       用“边沿次数、抖动、短脉冲、松手抖动”判断按键/焊点是否有问题。
 *
 * 采集分两层：
 *   - 中断：只累加边沿计数，连 1 ms 以内的毛刺也不会漏
 *   - 1 ms 轮询任务：维护电平状态、按住时长、5 ms/格的波形
 * 渲染在另一个核心上跑，避免整屏 SPI 刷新影响采样。
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "canvas.h"
#include "keytest.h"
#include "rlcd.h"

static const char *TAG = "keytest";

#define BTN_COUNT       2
#define BTN_BOOT_PIN    0
#define BTN_KEY_PIN     18

#define GLITCH_MS       20      /* 短于这个时长的按下记为“短脉冲” */
#define REL_BOUNCE_MS   30      /* 松手后这个窗口内的边沿记为“松开抖动” */
#define STUCK_MS        5000    /* 按住超过这个时长高亮 */
#define SUSPECT_BOUNCE  5       /* 一次按下内部跳变超过这个数提示可疑 */
#define SUSPECT_REL     3       /* 松手后跳变超过这个数提示可疑 */

#define WAVE_BUCKET_MS  5
#define WAVE_BUCKETS    354
#define WAVE_H          20

#define HDR_H           26
#define BTN_Y0          30
#define BTN_DY          76
#define LINE_DY         22

#define WAVE_X0         46
#define WAVE_Y0         194
#define WAVE_DY         24
#define SEP1_Y          172
#define SEP2_Y          244
#define FOOT_Y          250
#define FOOT2_Y         272

typedef struct {
    int              pin;
    const char      *name;
    /* 以下字段由采样任务写、渲染任务读；都是 32 位，读到的值最坏只差一帧 */
    volatile uint32_t press_cnt;     /* 上电以来的按下次数 */
    volatile uint32_t held_ms;       /* 当前按住时长，松开时为 0 */
    volatile uint32_t last_ms;       /* 最近一次按下的时长 */
    volatile uint32_t min_ms;
    volatile uint32_t max_ms;
    volatile uint32_t cur_edges;     /* 本次按下累计边沿数（含第一个下降沿） */
    volatile uint32_t last_edges;    /* 最近一次按下的总边沿数（含按下+松开） */
    volatile uint32_t rel_edges;     /* 最近一次松开后 30 ms 内的边沿数 */
    volatile uint32_t glitch_cnt;    /* 短脉冲次数 */
    volatile uint32_t idle_edges;    /* 松开状态下、超出抖动窗口的边沿数 */
    volatile uint32_t last_up_ms;    /* 最近一次松手的时刻（ms，0=还没按过） */
    /* 以下仅采样任务使用 */
    bool             down;
    int64_t          down_us;
    int64_t          released_us;
    uint32_t         edge_seen;
    bool             have_press;
} btn_t;

static btn_t s_btn[BTN_COUNT] = {
    { .pin = BTN_BOOT_PIN, .name = "BOOT" },
    { .pin = BTN_KEY_PIN,  .name = "KEY"  },
};

static volatile uint32_t s_edge_cnt[BTN_COUNT];
static volatile uint8_t  s_wave[BTN_COUNT][WAVE_BUCKETS];
static volatile uint32_t s_wave_slot;

/* ------------------------------------------------------------------ */
/* 中断：只做计数                                                   */
/* ------------------------------------------------------------------ */
static void IRAM_ATTR btn_isr(void *arg)
{
    const int i = (int)(intptr_t)arg;
    s_edge_cnt[i]++;
}

static void key_gpio_init(void)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        gpio_config_t io = { 0 };
        io.pin_bit_mask = 1ULL << s_btn[i].pin;
        io.mode         = GPIO_MODE_INPUT;
        io.pull_up_en   = GPIO_PULLUP_ENABLE;   /* 与正式固件保持一致 */
        io.pull_down_en = GPIO_PULLDOWN_DISABLE;
        io.intr_type    = GPIO_INTR_ANYEDGE;
        ESP_ERROR_CHECK(gpio_config(&io));
    }

    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    for (int i = 0; i < BTN_COUNT; i++) {
        ESP_ERROR_CHECK(gpio_isr_handler_add(s_btn[i].pin, btn_isr, (void *)(intptr_t)i));
    }
}

/* ------------------------------------------------------------------ */
/* 采样                                                             */
/* ------------------------------------------------------------------ */
static void wave_mark(int64_t now, int i, uint32_t edges, bool low)
{
    uint32_t slot = (uint32_t)(now / (WAVE_BUCKET_MS * 1000)) % WAVE_BUCKETS;

    while (s_wave_slot != slot) {
        s_wave_slot = (s_wave_slot + 1) % WAVE_BUCKETS;
        s_wave[0][s_wave_slot] = 0;
        s_wave[1][s_wave_slot] = 0;
    }

    if (low) {
        s_wave[i][slot] = 1;            /* 低电平：整格画满 */
    } else if (edges) {
        s_wave[i][slot] = 2;            /* 电平已回高但出现过边沿：画短线 */
    }
}

static void sample_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    int64_t last_burst_log = 0;

    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1));

        const int64_t now = esp_timer_get_time();

        for (int i = 0; i < BTN_COUNT; i++) {
            btn_t *b = &s_btn[i];

            const uint32_t cnt = s_edge_cnt[i];
            const uint32_t d   = cnt - b->edge_seen;   /* 本 tick 新增边沿 */
            b->edge_seen = cnt;

            const bool low = (gpio_get_level(b->pin) == 0);

            if (low && !b->down) {
                b->down        = true;
                b->down_us     = now;
                b->cur_edges   = d;
                b->press_cnt++;
                ESP_LOGI(TAG, "%s DOWN t=%lldms", b->name, (long long)(now / 1000));
            } else if (!low && b->down) {
                b->down        = false;
                b->cur_edges  += d;
                b->last_edges  = b->cur_edges;
                b->released_us = now;
                b->rel_edges   = 0;

                const uint32_t held = (uint32_t)((now - b->down_us) / 1000);
                b->last_ms = held;
                if (!b->have_press) {
                    b->have_press = true;
                    b->min_ms = held;
                    b->max_ms = held;
                } else {
                    if (held < b->min_ms) b->min_ms = held;
                    if (held > b->max_ms) b->max_ms = held;
                }
                if (held < GLITCH_MS) {
                    b->glitch_cnt++;
                }

                const uint32_t bounce = (b->last_edges > 2) ? (b->last_edges - 2) : 0;
                b->last_up_ms = (uint32_t)(now / 1000);
                ESP_LOGI(TAG, "%s UP   t=%lldms held=%ums edges=%u bounce=%u",
                         b->name, (long long)(now / 1000), (unsigned)held,
                         (unsigned)b->last_edges, (unsigned)bounce);
            } else if (low) {
                b->cur_edges += d;
            } else {
                /* 松开状态：区分“刚松手的抖动”和“空闲毛刺” */
                if (d) {
                    const uint32_t dt = (uint32_t)((now - b->released_us) / 1000);
                    if (b->released_us && dt <= REL_BOUNCE_MS) {
                        b->rel_edges += d;
                    } else {
                        b->idle_edges += d;
                    }
                    if (d >= 2 && now - last_burst_log > 50000) {
                        last_burst_log = now;
                        ESP_LOGW(TAG, "%s 抖动 +%u (电平=%d, 距松手 %ums)",
                                 b->name, (unsigned)d, low ? 0 : 1, (unsigned)dt);
                    }
                }
            }

            if (b->down) {
                b->held_ms = (uint32_t)((now - b->down_us) / 1000);
            } else {
                b->held_ms = 0;
            }

            wave_mark(now, i, d, low);
        }
    }
}

/* ------------------------------------------------------------------ */
/* 渲染                                                             */
/* ------------------------------------------------------------------ */
static uint32_t last_bounce(const btn_t *b)
{
    if (b->down) {
        return b->cur_edges > 1 ? (b->cur_edges - 1) : 0;
    }
    return b->last_edges > 2 ? (b->last_edges - 2) : 0;
}

static void render(void)
{
    char buf[96];

    cv_clear(true);

    /* 标题栏 */
    cv_fill_rect(0, 0, CV_W, HDR_H, false);
    cv_text(8, 3, "按键测试", 0, true);
    {
        const char *r = "BOOT=GPIO0  KEY=GPIO18";
        cv_text(CV_W - 8 - cv_text_width(r), 3, r, 0, true);
    }
    cv_hline(0, HDR_H, CV_W, false);

    /* 两个按键的数值区 */
    for (int i = 0; i < BTN_COUNT; i++) {
        const btn_t *b = &s_btn[i];
        const int y = BTN_Y0 + i * BTN_DY;

        cv_text(8, y, b->name, 0, false);

        /* 状态块 */
        const int bx = 56, bw = 56, bh = 20;
        if (b->down) {
            cv_fill_rect(bx, y - 1, bw, bh, false);
        } else {
            cv_frame(bx, y - 1, bw, bh, false);
        }
        cv_text(bx + 12, y + 2, b->down ? "按下" : "松开", 0, b->down);

        if (b->down) {
            snprintf(buf, sizeof(buf), "按住 %u ms", (unsigned)b->held_ms);
        } else {
            snprintf(buf, sizeof(buf), "按住 ---");
        }
        if (b->down && b->held_ms >= STUCK_MS) {
            cv_fill_rect(120, y - 2, 200, bh + 3, false);
            cv_text(124, y, buf, 0, true);
            cv_text(270, y, "卡键?", 0, true);
        } else {
            cv_text(124, y, buf, 0, false);
        }

        /* 次数 / 上次 / 抖动 */
        if (b->press_cnt == 0) {
            snprintf(buf, sizeof(buf), "次数 0  上次 ---  抖动 0  松开抖动 0");
        } else {
            snprintf(buf, sizeof(buf), "次数 %u  上次 %u  抖动 %u  松开抖动 %u",
                     (unsigned)b->press_cnt, (unsigned)b->last_ms,
                     (unsigned)last_bounce(b), (unsigned)b->rel_edges);
        }
        cv_text(8, y + LINE_DY, buf, 0, false);

        /* 最长 / 最短 / 短脉冲 / 空闲毛刺 */
        if (b->press_cnt == 0) {
            snprintf(buf, sizeof(buf), "最长 ---  最短 ---  短脉冲 0  空闲毛刺 0");
        } else {
            snprintf(buf, sizeof(buf), "最长 %u  最短 %u  短脉冲 %u  空闲毛刺 %u",
                     (unsigned)b->max_ms, (unsigned)b->min_ms,
                     (unsigned)b->glitch_cnt, (unsigned)b->idle_edges);
        }
        cv_text(8, y + 2 * LINE_DY, buf, 0, false);
    }

    /* 波形 */
    cv_hline(0, SEP1_Y, CV_W, false);
    cv_text(8, SEP1_Y + 4, "最近 1.8 秒  5ms/格  实心=低  短线=毛刺", 0, false);

    for (int i = 0; i < BTN_COUNT; i++) {
        const int y = WAVE_Y0 + i * WAVE_DY;
        cv_text(2, y + 2, s_btn[i].name, 0, false);

        const uint32_t cur = s_wave_slot;   /* 最新一格由采样任务维护 */
        for (int x = 0; x < WAVE_BUCKETS; x++) {
            const uint32_t slot = (cur + 1 + x) % WAVE_BUCKETS;
            const uint8_t  v    = s_wave[i][slot];
            if (v == 1) {
                cv_vline(WAVE_X0 + x, y + 1, WAVE_H - 2, false);
            } else if (v == 2) {
                cv_hline(WAVE_X0 + x, y + WAVE_H / 2, 1, false);
            }
        }
        cv_frame(WAVE_X0, y, WAVE_BUCKETS, WAVE_H, false);
    }

    /* 底部：最近一次事件 + 判定提示 */
    cv_hline(0, SEP2_Y, CV_W, false);

    {
        const btn_t *last = NULL;
        for (int i = 0; i < BTN_COUNT; i++) {
            if (s_btn[i].last_up_ms &&
                (!last || s_btn[i].last_up_ms > last->last_up_ms)) {
                last = &s_btn[i];
            }
        }
        if (last) {
            snprintf(buf, sizeof(buf), "最近: %s 松开 %ums 抖动 %u",
                     last->name, (unsigned)last->last_ms, (unsigned)last_bounce(last));
        } else {
            snprintf(buf, sizeof(buf), "最近: 等待按键 ...");
        }
        cv_text(8, FOOT_Y, buf, 0, false);
    }

    bool suspect = false;
    for (int i = 0; i < BTN_COUNT; i++) {
        const btn_t *b = &s_btn[i];
        if (!b->have_press) {
            continue;
        }
        if (last_bounce(b) > SUSPECT_BOUNCE ||
            b->rel_edges > SUSPECT_REL ||
            b->glitch_cnt > 0) {
            suspect = true;
        }
    }

    if (suspect) {
        const char *w = "抖动可疑";
        cv_fill_rect(0, FOOT2_Y - 2, CV_W, 22, false);
        cv_text(8, FOOT2_Y, "上电清零  波形中出现短线/多次跳变", 0, true);
        cv_text(CV_W - 8 - cv_text_width(w), FOOT2_Y, w, 0, true);
    } else {
        cv_text(8, FOOT2_Y, "上电清零  波形 5ms/格  短线=边沿毛刺", 0, false);
    }

    /* 心跳点：证明界面在刷新 */
    {
        static uint32_t tick;
        if ((tick++ / 5) & 1) {
            cv_fill_rect(CV_W - 8, FOOT_Y + 4, 5, 5, false);
        }
    }

    rlcd_blit(cv_buffer());
}

static void render_task(void *arg)
{
    (void)arg;
    for (;;) {
        render();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/* ------------------------------------------------------------------ */
void keytest_run(void)
{
    cv_init();
    ESP_ERROR_CHECK(rlcd_init());

    key_gpio_init();

    s_wave_slot = (uint32_t)(esp_timer_get_time() / (WAVE_BUCKET_MS * 1000)) % WAVE_BUCKETS;

    ESP_LOGI(TAG, "key test mode: BOOT=GPIO%d KEY=GPIO%d", BTN_BOOT_PIN, BTN_KEY_PIN);

    xTaskCreatePinnedToCore(sample_task, "keytest_smp", 3072, NULL, 6, NULL, 1);
    xTaskCreatePinnedToCore(render_task, "keytest_rd", 4096, NULL, 4, NULL, 0);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
