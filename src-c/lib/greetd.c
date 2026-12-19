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
    size_t len = strlen(json);
    if (len > LANE_GREETD_MAX) return -1;
    uint32_t hdr = (uint32_t)len;
    const char *p = (const char *)&hdr;
    size_t left = sizeof hdr;
    while (left) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w;
        left -= (size_t)w;
    }
    p = json;
    left = len;
    while (left) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w;
        left -= (size_t)w;
    }
    return 0;
}

int lane_greetd_create_session(int fd, const char *username)
{
    char json[512];
    int n = snprintf(json, sizeof json,
                     "{\"type\":\"create_session\",\"username\":\"%s\"}", username);
    if (n < 0 || (size_t)n >= sizeof json) return -1;
    return lane_greetd_send_json(fd, json);
}

int lane_greetd_start_session(int fd, const char *cmd, const char *env)
{
    char json[1024];
    int n;
    if (env && *env) {
        n = snprintf(json, sizeof json,
                     "{\"type\":\"start_session\",\"cmd\":[\"%s\"],\"env\":[\"%s\"]}",
                     cmd, env);
    } else {
        n = snprintf(json, sizeof json,
                     "{\"type\":\"start_session\",\"cmd\":[\"%s\"]}", cmd);
    }
    if (n < 0 || (size_t)n >= sizeof json) return -1;
    return lane_greetd_send_json(fd, json);
}

int lane_greetd_cancel_session(int fd)
{
    return lane_greetd_send_json(fd, "{\"type\":\"cancel_session\"}");
}

int lane_greetd_recv(int fd, char *buf, size_t cap, int timeout_ms)
{
    uint32_t hdr = 0;
    size_t got = 0;
    while (got < sizeof hdr) {
        struct pollfd pf = { .fd = fd, .events = POLLIN, .revents = 0 };
        int pr = poll(&pf, 1, timeout_ms);
        if (pr <= 0) return -1;
        ssize_t r = read(fd, (char *)&hdr + got, sizeof hdr - got);
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    if (hdr == 0 || (size_t)hdr >= cap) return -1;

    got = 0;
    while (got < (size_t)hdr) {
        struct pollfd pf = { .fd = fd, .events = POLLIN, .revents = 0 };
        int pr = poll(&pf, 1, timeout_ms);
        if (pr <= 0) return -1;
        ssize_t r = read(fd, buf + got, hdr - got);
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    buf[hdr] = '\0';
    return 0;
}

static const char *lane_json_find(const char *json, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *k = strstr(json, pat);
    if (!k) return NULL;
    const char *colon = strchr(k + strlen(pat), ':');
    if (!colon) return NULL;
    colon++;
    while (*colon == ' ' || *colon == '\t') colon++;
    return colon;
}

static void lane_json_copy_string(const char *v, char *out, size_t cap)
{
    if (*v != '"') {
        out[0] = '\0';
        return;
    }
    v++;
    size_t o = 0;
    while (*v && *v != '"' && o < cap - 1) {
        if (*v == '\\' && v[1]) v++;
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
    if (v && *v == '"') lane_json_copy_string(v, out->type, sizeof out->type);

    v = lane_json_find(json, "error");
    if (v && *v == '"') lane_json_copy_string(v, out->error, sizeof out->error);

    v = lane_json_find(json, "next");
    if (v && *v == '"') lane_json_copy_string(v, out->next, sizeof out->next);

    v = lane_json_find(json, "success");
    if (v) {
        if (!strncmp(v, "true", 4)) out->success = 1;
        else if (!strncmp(v, "false", 5)) out->success = 0;
    }
    return out->success == -1 ? -1 : 0;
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

int lane_lineedit_backspace(lane_lineedit *e)
{
    if (!e->len) return -1;
    e->buf[--e->len] = '\0';
    return 0;
}

const char *lane_lineedit_text(const lane_lineedit *e)
{
    return e->buf;
}
