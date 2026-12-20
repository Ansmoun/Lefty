#include "lane/greetd.h"

#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int lane_greetd_write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    while (len) {
        ssize_t n = write(fd, p, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int lane_greetd_read_all(int fd, void *buf, size_t len, int timeout_ms)
{
    unsigned char *p = buf;
    size_t got = 0;
    while (got < len) {
        struct pollfd pf = { .fd = fd, .events = POLLIN, .revents = 0 };
        int pr;
        do {
            pr = poll(&pf, 1, timeout_ms);
        } while (pr < 0 && errno == EINTR);
        if (pr <= 0) return -1;

        ssize_t n = read(fd, p + got, len - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

int lane_greetd_connect(void)
{
    const char *path = getenv("GREETD_SOCK");
    if (!path || !*path) return -1;

    struct sockaddr_un sa;
    if (strlen(path) >= sizeof sa.sun_path) return -1;

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;

    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    strncpy(sa.sun_path, path, sizeof sa.sun_path - 1);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int lane_greetd_send_json(int fd, const char *json)
{
    if (!json) return -1;
    size_t len = strlen(json);
    if (len == 0 || len >= LANE_GREETD_MAX || len > UINT32_MAX) return -1;

    uint32_t hdr = (uint32_t)len;
    if (lane_greetd_write_all(fd, &hdr, sizeof hdr) != 0) return -1;
    return lane_greetd_write_all(fd, json, len);
}

static int lane_json_quote(const char *value, char *out, size_t cap)
{
    if (!value || cap < 3) return -1;
    size_t pos = 0;
    out[pos++] = '"';

    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        const char *escape = NULL;
        char unicode[7];
        switch (*p) {
        case '"': escape = "\\\""; break;
        case '\\': escape = "\\\\"; break;
        case '\b': escape = "\\b"; break;
        case '\f': escape = "\\f"; break;
        case '\n': escape = "\\n"; break;
        case '\r': escape = "\\r"; break;
        case '\t': escape = "\\t"; break;
        default:
            if (*p < 0x20) {
                snprintf(unicode, sizeof unicode, "\\u%04x", (unsigned)*p);
                escape = unicode;
            }
            break;
        }

        size_t n = escape ? strlen(escape) : 1;
        if (pos + n + 2 > cap) return -1;
        if (escape) {
            memcpy(out + pos, escape, n);
        } else {
            out[pos] = (char)*p;
        }
        pos += n;
    }

    out[pos++] = '"';
    out[pos] = '\0';
    return 0;
}

int lane_greetd_create_session(int fd, const char *username)
{
    char quoted[LANE_GREETD_MAX];
    char json[LANE_GREETD_MAX];
    if (lane_json_quote(username, quoted, sizeof quoted) != 0) return -1;
    int n = snprintf(json, sizeof json,
                     "{\"type\":\"create_session\",\"username\":%s}", quoted);
    if (n < 0 || (size_t)n >= sizeof json) return -1;
    return lane_greetd_send_json(fd, json);
}

int lane_greetd_post_auth_response(int fd, const char *response)
{
    char json[LANE_GREETD_MAX];
    int n;
    if (response) {
        char quoted[LANE_GREETD_MAX];
        if (lane_json_quote(response, quoted, sizeof quoted) != 0) return -1;
        n = snprintf(json, sizeof json,
                     "{\"type\":\"post_auth_message_response\",\"response\":%s}", quoted);
    } else {
        n = snprintf(json, sizeof json,
                     "{\"type\":\"post_auth_message_response\"}");
    }
    if (n < 0 || (size_t)n >= sizeof json) return -1;
    return lane_greetd_send_json(fd, json);
}

static int lane_json_append(char *json, size_t cap, size_t *used, const char *text)
{
    size_t n = strlen(text);
    if (*used + n + 1 > cap) return -1;
    memcpy(json + *used, text, n + 1);
    *used += n;
    return 0;
}

static int lane_json_append_string(char *json, size_t cap, size_t *used,
                                   const char *value)
{
    char quoted[LANE_GREETD_MAX];
    if (lane_json_quote(value, quoted, sizeof quoted) != 0) return -1;
    return lane_json_append(json, cap, used, quoted);
}

int lane_greetd_start_session_argv(int fd, const char *const argv[], size_t argc,
                                   const char *const envp[], size_t envc)
{
    if (!argv || argc == 0 || !argv[0] || !*argv[0]) return -1;
    if (envc && !envp) return -1;

    char json[LANE_GREETD_MAX];
    size_t used = 0;
    json[0] = '\0';
    if (lane_json_append(json, sizeof json, &used,
                         "{\"type\":\"start_session\",\"cmd\":[") != 0)
        return -1;
    for (size_t i = 0; i < argc; i++) {
        if (!argv[i] || !*argv[i]) return -1;
        if (i && lane_json_append(json, sizeof json, &used, ",") != 0) return -1;
        if (lane_json_append_string(json, sizeof json, &used, argv[i]) != 0)
            return -1;
    }
    if (lane_json_append(json, sizeof json, &used, "]") != 0) return -1;

    if (envc) {
        if (lane_json_append(json, sizeof json, &used, ",\"env\":[") != 0)
            return -1;
        for (size_t i = 0; i < envc; i++) {
            if (!envp[i]) return -1;
            if (i && lane_json_append(json, sizeof json, &used, ",") != 0)
                return -1;
            if (lane_json_append_string(json, sizeof json, &used, envp[i]) != 0)
                return -1;
        }
        if (lane_json_append(json, sizeof json, &used, "]") != 0) return -1;
    }
    if (lane_json_append(json, sizeof json, &used, "}") != 0) return -1;
    return lane_greetd_send_json(fd, json);
}

int lane_greetd_start_session(int fd, const char *cmd, const char *env)
{
    const char *argv[] = { cmd };
    const char *envp[] = { env };
    return lane_greetd_start_session_argv(fd, argv, 1,
                                          env && *env ? envp : NULL,
                                          env && *env ? 1U : 0U);
}

int lane_greetd_cancel_session(int fd)
{
    return lane_greetd_send_json(fd, "{\"type\":\"cancel_session\"}");
}

int lane_greetd_recv(int fd, char *buf, size_t cap, int timeout_ms)
{
    if (!buf || cap < 2) return -1;
    uint32_t len = 0;
    if (lane_greetd_read_all(fd, &len, sizeof len, timeout_ms) != 0) return -1;
    if (len == 0 || (size_t)len >= cap) return -1;
    if (lane_greetd_read_all(fd, buf, len, timeout_ms) != 0) return -1;
    buf[len] = '\0';
    return 0;
}

static const char *lane_json_find(const char *json, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = json;
    while ((p = strstr(p, pat)) != NULL) {
        const char *before = p;
        while (before > json && (before[-1] == ' ' || before[-1] == '\t' ||
                                 before[-1] == '\r' || before[-1] == '\n'))
            before--;
        if (before == json || (before[-1] != '{' && before[-1] != ',')) {
            p += strlen(pat);
            continue;
        }
        const char *colon = strchr(p + strlen(pat), ':');
        if (!colon) return NULL;
        colon++;
        while (*colon == ' ' || *colon == '\t' || *colon == '\r' || *colon == '\n')
            colon++;
        return colon;
    }
    return NULL;
}

static int lane_json_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void lane_json_copy_string(const char *v, char *out, size_t cap)
{
    if (!cap) return;
    if (*v != '"') {
        out[0] = '\0';
        return;
    }
    v++;
    size_t o = 0;
    while (*v && *v != '"' && o < cap - 1) {
        if (*v == '\\' && v[1]) {
            v++;
            switch (*v) {
            case 'n': out[o++] = '\n'; v++; continue;
            case 'r': out[o++] = '\r'; v++; continue;
            case 't': out[o++] = '\t'; v++; continue;
            case 'b': out[o++] = '\b'; v++; continue;
            case 'f': out[o++] = '\f'; v++; continue;
            case 'u': {
                if (strlen(v) < 5) return;
                int cp = 0;
                for (int i = 1; i <= 4; i++) {
                    int h = lane_json_hex(v[i]);
                    if (h < 0) return;
                    cp = cp * 16 + h;
                }
                if (cp < 0x80 && o < cap - 1) out[o++] = (char)cp;
                v += 5;
                continue;
            }
            default:
                out[o++] = *v;
                v++;
                continue;
            }
        }
        out[o++] = *v++;
    }
    out[o] = '\0';
}

int lane_greetd_parse(const char *json, lane_greetd_response *out)
{
    if (!json || !out) return -1;
    memset(out, 0, sizeof *out);
    out->success = -1;

    const char *v = lane_json_find(json, "type");
    if (!v || *v != '"') return -1;
    lane_json_copy_string(v, out->type, sizeof out->type);
    if (!out->type[0]) return -1;

    if (!strcmp(out->type, "success")) {
        out->success = 1;
        return 0;
    }
    if (!strcmp(out->type, "error")) {
        out->success = 0;
        v = lane_json_find(json, "description");
        if (!v) v = lane_json_find(json, "error");
        if (v) lane_json_copy_string(v, out->error, sizeof out->error);
        v = lane_json_find(json, "error_type");
        if (v) lane_json_copy_string(v, out->error_type, sizeof out->error_type);
        return 0;
    }
    if (!strcmp(out->type, "auth_message")) {
        v = lane_json_find(json, "auth_message_type");
        if (v) lane_json_copy_string(v, out->auth_message_type, sizeof out->auth_message_type);
        v = lane_json_find(json, "auth_message");
        if (v) lane_json_copy_string(v, out->auth_message, sizeof out->auth_message);
        return 0;
    }
    return -1;
}

void lane_lineedit_reset(lane_lineedit *e)
{
    e->buf[0] = '\0';
    e->len = 0;
}

int lane_lineedit_push(lane_lineedit *e, char c)
{
    if (c < 32 || c > 126) return -1;
    if (e->len >= (int)sizeof e->buf - 1) return -1;
    e->buf[e->len++] = c;
    e->buf[e->len] = '\0';
    return 0;
}

int lane_lineedit_push_utf8(lane_lineedit *e, const char *text)
{
    if (!e || !text || !*text) return -1;
    if (e->len < 0 || (size_t)e->len >= sizeof e->buf) return -1;
    size_t n = strlen(text);
    if (n > (size_t)sizeof e->buf - (size_t)e->len - 1) return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32 || c == 127) return -1;
    }
    memcpy(e->buf + e->len, text, n);
    e->len += (int)n;
    e->buf[e->len] = '\0';
    return 0;
}

int lane_lineedit_backspace(lane_lineedit *e)
{
    if (!e->len) return -1;
    size_t start = (size_t)e->len - 1;
    while (start > 0 &&
           ((unsigned char)e->buf[start] & 0xc0U) == 0x80U)
        start--;
    e->buf[start] = '\0';
    e->len = (int)start;
    return 0;
}

const char *lane_lineedit_text(const lane_lineedit *e)
{
    return e->buf;
}
