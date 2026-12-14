#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KEY_ID_BOOT = 0,   /* BOOT (GPIO0) */
    KEY_ID_USER,       /* KEY  (GPIO18) */
    KEY_ID_COUNT,
} key_id_t;

typedef enum {
    KEY_EV_NONE = 0,
    KEY_EV_SHORT,      /* 松开时判定：按住 20 ms ~ 长按阈值 */
    KEY_EV_LONG,       /* 按住达到阈值时立即判定，松开不再补发短按 */
} key_ev_t;

typedef struct {
    key_id_t id;
    key_ev_t ev;
    uint32_t held_ms;
} key_event_t;

/** 配置按键 GPIO（上拉输入） */
void key_init(void);

/** 启动 5 ms 采样任务；事件非阻塞地放进内部队列 */
void key_start(void);

/** 取一个按键事件（非阻塞）。队列空时返回 false。 */
bool key_next_event(key_event_t *out);

/** 开机时长按 KEY 检测：连续按住 ms 毫秒返回 true，中途松开返回 false */
bool key_boot_held(uint32_t ms);

#ifdef __cplusplus
}
#endif
