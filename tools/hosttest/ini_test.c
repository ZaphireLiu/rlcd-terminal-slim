/*
 * INI 解析器的主机测试（gcc 直接编译，不需要 ESP-IDF 或板子）。
 * 运行：tools/hosttest/run.sh
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "ini.h"

static int g_fail;

typedef struct {
    char key[64];
    char value[INI_LINE_MAX];
} kv_t;

static kv_t g_kv[16];
static int  g_n;
static int  g_stop_after = -1;   /* >= 0：第 N 次回调后返回 false */

static bool on_kv(const char *key, const char *value, void *ctx)
{
    (void)ctx;
    if (g_n < 16) {
        snprintf(g_kv[g_n].key, sizeof(g_kv[0].key), "%s", key);
        snprintf(g_kv[g_n].value, sizeof(g_kv[0].value), "%s", value);
    }
    g_n++;
    return !(g_stop_after >= 0 && g_n >= g_stop_after);
}

static void reset(void)
{
    memset(g_kv, 0, sizeof(g_kv));
    g_n = 0;
    g_stop_after = -1;
}

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

static ini_stats_t parse(const char *text)
{
    ini_stats_t st;
    const int rc = ini_parse(text, strlen(text), on_kv, NULL, &st);
    expect(rc == 0, "ini_parse 返回 0", text);
    return st;
}

static void expect_pair(int idx, const char *key, const char *value)
{
    char detail[160];
    snprintf(detail, sizeof(detail), "第 %d 对 = %s / %s", idx,
             idx < g_n ? g_kv[idx].key : "(none)",
             idx < g_n ? g_kv[idx].value : "(none)");
    expect(idx < g_n && strcmp(g_kv[idx].key, key) == 0 &&
               strcmp(g_kv[idx].value, value) == 0,
           "键值对不符", detail);
}

static void test_basic(void)
{
    reset();
    ini_stats_t st = parse("link = wifi\nrefresh_s = 600\n");
    expect(st.parsed == 2, "basic parsed", NULL);
    expect_pair(0, "link", "wifi");
    expect_pair(1, "refresh_s", "600");
}

static void test_bom_crlf(void)
{
    reset();
    ini_stats_t st = parse("\xEF\xBB\xBFk = v\r\nk2 = v2\r\n");
    expect(st.parsed == 2, "bom/crlf parsed", NULL);
    expect_pair(0, "k", "v");
    expect_pair(1, "k2", "v2");
}

static void test_spaces_case(void)
{
    reset();
    ini_stats_t st = parse("  WIFI_SSID   =   my ssid   \n");
    expect(st.parsed == 1, "spaces/case parsed", NULL);
    expect_pair(0, "wifi_ssid", "my ssid");
}

static void test_comments(void)
{
    reset();
    ini_stats_t st = parse("# 整行注释\n"
                           "   ; 缩进注释\n"
                           "\n"
                           "k = v ; 行尾注释\n"
                           "k2 = v2 # 另一种行尾注释\n"
                           "k3 = has#tag\n");
    expect(st.parsed == 3, "comments parsed", NULL);
    expect_pair(0, "k", "v");
    expect_pair(1, "k2", "v2");
    expect_pair(2, "k3", "has#tag");   /* 前面没有空白，不当注释 */
}

static void test_semicolon_in_value(void)
{
    reset();
    ini_stats_t st = parse("wifi_pass = p@ss;word\n");
    expect(st.parsed == 1, "semicolon parsed", NULL);
    expect_pair(0, "wifi_pass", "p@ss;word");
}

static void test_no_separator(void)
{
    reset();
    ini_stats_t st = parse("garbage line\nk = v\n= nokey\n");
    expect(st.parsed == 1, "no_sep parsed", NULL);
    expect(st.no_sep == 2, "no_sep 计数", NULL);
    expect_pair(0, "k", "v");
}

static void test_too_long(void)
{
    char buf[400];
    memset(buf, 'a', sizeof(buf));
    buf[sizeof(buf) - 1] = '\0';
    /* 把换行放在超长行之后 */
    char text[420];
    snprintf(text, sizeof(text), "%s\nk = v\n", buf);
    reset();
    ini_stats_t st = parse(text);
    expect(st.too_long == 1, "too_long 计数", NULL);
    expect(st.parsed == 1, "too_long 后续行照常解析", NULL);
    expect_pair(0, "k", "v");
}

static void test_empty_value(void)
{
    reset();
    ini_stats_t st = parse("k =\nk2 =   \n");
    expect(st.parsed == 2, "empty value parsed", NULL);
    expect_pair(0, "k", "");
    expect_pair(1, "k2", "");
}

static void test_duplicate(void)
{
    reset();
    ini_stats_t st = parse("k = 1\nk = 2\n");
    expect(st.parsed == 2, "duplicate parsed", NULL);
    expect_pair(1, "k", "2");
}

static void test_no_trailing_newline(void)
{
    reset();
    ini_stats_t st = parse("k = v");
    expect(st.parsed == 1, "no trailing newline", NULL);
    expect_pair(0, "k", "v");
}

static void test_empty_and_comments_only(void)
{
    reset();
    ini_stats_t st = parse("\n\n# only comment\n   \n");
    expect(st.parsed == 0, "空内容 parsed=0", NULL);
    expect(st.no_sep == 0, "空内容 no_sep=0", NULL);
}

static void test_utf8_value(void)
{
    reset();
    ini_stats_t st = parse("projects = 42:工作, 87:生活\n");
    expect(st.parsed == 1, "utf8 parsed", NULL);
    expect_pair(0, "projects", "42:工作, 87:生活");
}

static void test_handler_abort(void)
{
    reset();
    g_stop_after = 2;
    ini_stats_t st = parse("a = 1\nb = 2\nc = 3\n");
    expect(st.parsed == 2, "回调返回 false 后中止", NULL);
    expect(g_n == 2, "回调只进了 2 次", NULL);
}

static void test_invalid_args(void)
{
    ini_stats_t st;
    expect(ini_parse(NULL, 0, on_kv, NULL, &st) == -1, "text=NULL 返回 -1", NULL);
    expect(ini_parse("k=v", 3, NULL, NULL, &st) == -1, "fn=NULL 返回 -1", NULL);
}

static void test_long_value_kept(void)
{
    char text[300];
    memset(text, 'x', 200);
    text[200] = '\0';
    char line[320];
    snprintf(line, sizeof(line), "vk_filter = %s\n", text);
    reset();
    ini_stats_t st = parse(line);
    expect(st.parsed == 1, "长 value parsed", NULL);
    expect(g_n == 1 && strlen(g_kv[0].value) == 200, "200 字符 value 完整", NULL);
}

int main(void)
{
    test_basic();
    test_bom_crlf();
    test_spaces_case();
    test_comments();
    test_semicolon_in_value();
    test_no_separator();
    test_too_long();
    test_empty_value();
    test_duplicate();
    test_no_trailing_newline();
    test_empty_and_comments_only();
    test_utf8_value();
    test_handler_abort();
    test_invalid_args();
    test_long_value_kept();

    if (g_fail) {
        printf("ini_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("ini_test: 全部通过\n");
    return 0;
}
