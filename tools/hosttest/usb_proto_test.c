/*
 * USB 帧编解码的主机测试。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>

#include "usb_proto.h"

static int g_fail;

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

typedef struct {
    int  count;
    char last[256];
    size_t last_len;
} sink_t;

static void on_frame(const char *payload, size_t len, void *ctx)
{
    sink_t *s = (sink_t *)ctx;
    s->count++;
    s->last_len = len;
    const size_t n = len < sizeof(s->last) - 1 ? len : sizeof(s->last) - 1;
    memcpy(s->last, payload, n);
    s->last[n] = '\0';
}

static void test_roundtrip(void)
{
    const char *msg = "{\"type\":\"sub\",\"project_id\":3,\"gen\":1}";
    char frame[256];
    const int n = usb_proto_encode(msg, strlen(msg), frame, sizeof(frame));
    expect(n > 0, "编码成功", NULL);
    expect(frame[0] == USB_PROTO_STX, "STX 开头", NULL);
    expect(frame[n - 1] == '\n', "换行结尾", NULL);

    char buf[256];
    usb_proto_parser_t p;
    usb_proto_parser_init(&p, buf, sizeof(buf));
    sink_t sink = { 0 };
    const int frames = usb_proto_feed(&p, (const uint8_t *)frame, (size_t)n,
                                      on_frame, &sink);
    expect(frames == 1 && sink.count == 1, "解码 1 帧", NULL);
    expect(strcmp(sink.last, msg) == 0, "payload 一致", sink.last);
    expect(sink.last_len == strlen(msg), "长度一致", NULL);
}

static void test_split_and_logs(void)
{
    const char *msg1 = "{\"type\":\"ping\",\"ts\":1797311469}";
    const char *msg2 = "{\"type\":\"sys\",\"weather\":\"阴 -1°/-6°\"}";
    char f1[256], f2[256];
    const int n1 = usb_proto_encode(msg1, strlen(msg1), f1, sizeof(f1));
    const int n2 = usb_proto_encode(msg2, strlen(msg2), f2, sizeof(f2));

    char stream[1024];
    size_t pos = 0;
    const char *log = "I (123) app: hello\n";
    memcpy(stream + pos, log, strlen(log)); pos += strlen(log);
    memcpy(stream + pos, f1, (size_t)n1); pos += (size_t)n1;
    memcpy(stream + pos, "garbage", 7); pos += 7;
    memcpy(stream + pos, f2, (size_t)n2); pos += (size_t)n2;

    char buf[256];
    usb_proto_parser_t p;
    usb_proto_parser_init(&p, buf, sizeof(buf));
    sink_t sink = { 0 };
    /* 逐字节喂入，模拟 USB 串口分块 */
    for (size_t i = 0; i < pos; i++) {
        usb_proto_feed_byte(&p, (uint8_t)stream[i], on_frame, &sink);
    }
    expect(sink.count == 2, "日志/垃圾中提取 2 帧", NULL);
    expect(strcmp(sink.last, msg2) == 0, "第二帧 payload", sink.last);
}

static void test_bad_length(void)
{
    char buf[32];
    usb_proto_parser_t p;
    usb_proto_parser_init(&p, buf, sizeof(buf));
    sink_t sink = { 0 };
    const char *bad = "\x02" "99999" "\x03" "x\n";
    usb_proto_feed(&p, (const uint8_t *)bad, strlen(bad), on_frame, &sink);
    expect(sink.count == 0, "超长帧被拒绝", NULL);

    usb_proto_parser_init(&p, buf, sizeof(buf));
    const char *ok = "\x02" "2" "\x03" "{}" "\n";
    usb_proto_feed(&p, (const uint8_t *)ok, strlen(ok), on_frame, &sink);
    expect(sink.count == 1 && strcmp(sink.last, "{}") == 0, "坏帧后仍可恢复", NULL);

    usb_proto_parser_init(&p, buf, sizeof(buf));
    const char *no_digits = "\x02" "\x03" "{}" "\n";
    usb_proto_feed(&p, (const uint8_t *)no_digits, strlen(no_digits), on_frame, &sink);
    expect(sink.count == 1, "空长度头不崩溃且不增加帧", NULL);

    char small[8];
    expect(usb_proto_encode("1234567890", 10, small, sizeof(small)) < 0,
           "输出缓冲不足返回 -1", NULL);
    expect(usb_proto_encode("x", 1, small, 3) < 0, "最小空间不足", NULL);
}

int main(void)
{
    test_roundtrip();
    test_split_and_logs();
    test_bad_length();
    if (g_fail) {
        printf("usb_proto_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("usb_proto_test: 全部通过\n");
    return 0;
}
