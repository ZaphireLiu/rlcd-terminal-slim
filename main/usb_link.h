#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fetch.h"
#include "vikunja.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 启动 USB agent 协议任务（link=usb 时由 fetch_init 调用） */
void usb_link_init(void);

/** 发起一次任务请求（发送 sub 帧）；已有请求在途时返回 false */
bool usb_link_request(vk_list_t *dst, uint32_t project_id, uint32_t gen);

bool usb_link_busy(void);
bool usb_link_poll_result(fetch_result_t *out);

/** 取消在途请求并丢弃未取走的结果（断线/重连时用） */
void usb_link_cancel(void);

/** agent 是否在线（最近 30s 内收到过有效帧） */
bool usb_link_online(void);

/** 取走一笔待处理的天气/通知更新（非阻塞） */
bool usb_link_poll_weather(char *out, size_t out_len);
bool usb_link_poll_notify(char *out, size_t out_len, int64_t *expires_at);

#ifdef __cplusplus
}
#endif
