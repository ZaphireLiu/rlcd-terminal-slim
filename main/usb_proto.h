#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* USB 帧格式：\x02<ASCII 十进制长度>\x03<payload>\n */
#define USB_PROTO_STX          0x02
#define USB_PROTO_ETX          0x03
#define USB_PROTO_MAX_PAYLOAD  65536

typedef struct {
    char    *buf;        /* 调用方提供，容量至少 max_payload + 1 */
    size_t   cap;
    uint32_t state;
    uint32_t expect;     /* 帧头声明的 payload 字节数 */
    uint32_t got;
    uint32_t digits;     /* 已累计的十进制数值 */
    uint8_t  digit_n;
} usb_proto_parser_t;

typedef void (*usb_proto_frame_cb)(const char *payload, size_t len, void *ctx);

/** 初始化解析器；buf 需至少能容纳 max_payload + 1 字节 */
void usb_proto_parser_init(usb_proto_parser_t *p, char *buf, size_t cap);

/** 逐字节喂入；返回本次解析出的完整帧数 */
int usb_proto_feed_byte(usb_proto_parser_t *p, uint8_t c,
                        usb_proto_frame_cb cb, void *ctx);

/** 喂入一段字节流；返回完整帧数 */
int usb_proto_feed(usb_proto_parser_t *p, const uint8_t *data, size_t n,
                   usb_proto_frame_cb cb, void *ctx);

/**
 * 组装一帧到 out。
 * @return 总字节数；payload 非法或 out 容量不足返回 -1
 */
int usb_proto_encode(const char *payload, size_t payload_len,
                     char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
