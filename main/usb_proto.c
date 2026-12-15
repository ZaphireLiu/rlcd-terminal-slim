/*
 * USB 帧编解码（纯 C，可在主机上直接测）。
 * 帧格式：\x02<ASCII 十进制长度>\x03<payload>\n
 */
#include <stdio.h>
#include <string.h>

#include "usb_proto.h"

enum {
    ST_SEEK = 0,
    ST_LEN,
    ST_PAYLOAD,
    ST_END,
};

void usb_proto_parser_init(usb_proto_parser_t *p, char *buf, size_t cap)
{
    if (!p) {
        return;
    }
    memset(p, 0, sizeof(*p));
    p->buf = buf;
    p->cap = cap;
    p->state = ST_SEEK;
}

static void reset_len(usb_proto_parser_t *p)
{
    p->state   = ST_LEN;
    p->expect  = 0;
    p->got     = 0;
    p->digits  = 0;
    p->digit_n = 0;
}

int usb_proto_feed_byte(usb_proto_parser_t *p, uint8_t c,
                        usb_proto_frame_cb cb, void *ctx)
{
    if (!p) {
        return 0;
    }
    switch (p->state) {
    case ST_SEEK:
        if (c == USB_PROTO_STX) {
            reset_len(p);
        }
        return 0;

    case ST_LEN:
        if (c >= '0' && c <= '9') {
            if (p->digit_n >= 6) {          /* 超过 999999，非法长度 */
                p->state = ST_SEEK;
                return 0;
            }
            p->digits = p->digits * 10u + (uint32_t)(c - '0');
            p->digit_n++;
            return 0;
        }
        if (c == USB_PROTO_ETX && p->digit_n > 0 &&
            p->digits > 0 && p->digits < p->cap &&
            p->digits <= USB_PROTO_MAX_PAYLOAD) {
            p->expect = p->digits;
            p->got    = 0;
            /* 空 payload 也允许，但业务 JSON 不会为空；统一按字节处理 */
            p->state = ST_PAYLOAD;
        } else {
            p->state = ST_SEEK;
        }
        return 0;

    case ST_PAYLOAD:
        if (!p->buf || p->got >= p->cap - 1 || p->got >= p->expect) {
            p->state = ST_SEEK;
            return 0;
        }
        p->buf[p->got++] = (char)c;
        if (p->got == p->expect) {
            p->buf[p->got] = '\0';
            p->state = ST_END;
        }
        return 0;

    case ST_END:
        if (c == '\n') {
            p->state = ST_SEEK;
            if (cb) {
                cb(p->buf, p->expect, ctx);
            }
            return 1;
        }
        if (c == '\r') {
            return 0;   /* 容忍 CRLF */
        }
        /* 帧尾损坏：丢弃该帧，若当前字节是 STX 则直接开始下一帧 */
        p->state = (c == USB_PROTO_STX) ? ST_LEN : ST_SEEK;
        if (c == USB_PROTO_STX) {
            reset_len(p);
        }
        return 0;

    default:
        p->state = ST_SEEK;
        return 0;
    }
}

int usb_proto_feed(usb_proto_parser_t *p, const uint8_t *data, size_t n,
                   usb_proto_frame_cb cb, void *ctx)
{
    int frames = 0;
    for (size_t i = 0; i < n; i++) {
        frames += usb_proto_feed_byte(p, data[i], cb, ctx);
    }
    return frames;
}

int usb_proto_encode(const char *payload, size_t payload_len,
                     char *out, size_t out_cap)
{
    if (!payload || !out || payload_len == 0 ||
        payload_len > USB_PROTO_MAX_PAYLOAD) {
        return -1;
    }
    char hdr[16];
    const int hn = snprintf(hdr, sizeof(hdr), "\x02%u\x03", (unsigned)payload_len);
    if (hn < 0) {
        return -1;
    }
    const size_t total = (size_t)hn + payload_len + 1;
    if (total > out_cap) {
        return -1;
    }
    memcpy(out, hdr, (size_t)hn);
    memcpy(out + hn, payload, payload_len);
    out[total - 1] = '\n';
    return (int)total;
}
