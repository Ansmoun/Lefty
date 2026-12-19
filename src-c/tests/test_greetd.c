#include "lane/greeter.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int n_fail = 0;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FALLA: %s (%s:%d)\n", #cond, __FILE__, __LINE__); n_fail++; } } while (0)

static void test_parse(void)
{
    lane_greetd_response r;
    CHECK(lane_greetd_parse("{\"type\":\"response\",\"success\":true}", &r) == 0);
    CHECK(strcmp(r.type, "response") == 0);
    CHECK(r.success == 1);
    CHECK(r.error[0] == '\0');

    CHECK(lane_greetd_parse("{\"type\":\"response\",\"success\":false,\"error\":\"login_incorrect\"}", &r) == 0);
    CHECK(r.success == 0);
    CHECK(strcmp(r.error, "login_incorrect") == 0);

    CHECK(lane_greetd_parse("{\"type\":\"response\",\"success\":true,\"next\":\"password\"}", &r) == 0);
    CHECK(strcmp(r.next, "password") == 0);

    CHECK(lane_greetd_parse("{\"type\":\"response\",\"error\":\"x\"}", &r) == -1);
    CHECK(lane_greetd_parse(NULL, &r) == -1);
    CHECK(lane_greetd_parse("no json", &r) == -1);

    CHECK(lane_greetd_parse("{\"type\":\"gibberish \\\" escaped\",\"success\":false}", &r) == 0);
    CHECK(strcmp(r.type, "gibberish \" escaped") == 0);
}

static void test_lineedit(void)
{
    lane_lineedit e;
    lane_lineedit_reset(&e);
    CHECK(lane_lineedit_text(&e)[0] == '\0');
    CHECK(lane_lineedit_push(&e, 'a') == 0);
    CHECK(lane_lineedit_push(&e, 'b') == 0);
    CHECK(strcmp(lane_lineedit_text(&e), "ab") == 0);
    CHECK(lane_lineedit_backspace(&e) == 0);
    CHECK(strcmp(lane_lineedit_text(&e), "a") == 0);
    CHECK(lane_lineedit_backspace(&e) == 0);
    CHECK(lane_lineedit_backspace(&e) == -1);
    CHECK(lane_lineedit_push(&e, '\n') == -1);
    for (int i = 0; i < 300; i++) lane_lineedit_push(&e, 'x');
    CHECK(e.len == 255);
    lane_lineedit_reset(&e);
    CHECK(e.len == 0);
}

static int read_full(int fd, void *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        ssize_t n = read(fd, (char *)buf + got, len - got);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int read_message(int fd, char *buf, size_t cap)
{
    uint32_t hdr = 0;
    if (read_full(fd, &hdr, sizeof hdr) != 0) return -1;
    if (hdr == 0 || (size_t)hdr >= cap) return -1;
    if (read_full(fd, buf, hdr) != 0) return -1;
    buf[hdr] = '\0';
    return 0;
}

static int test_roundtrip(void)
{
    char path[64];
    snprintf(path, sizeof path, "/tmp/lg-%d", (int)getpid());
    setenv("GREETD_SOCK", path, 1);
    unlink(path);

    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    if (srv < 0) return 1;
    struct { unsigned short family; char path[108]; } addr = {0};
    addr.family = 1;
    snprintf(addr.path, sizeof addr.path, "%s", path);
    if (bind(srv, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(srv, 1) != 0) {
        close(srv);
        unlink(path);
        return 1;
    }

    int pid = fork();
    if (pid == 0) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) _exit(1);
        char buf[2048];
        uint32_t hdr;
        if (read(c, &hdr, 4) != 4) _exit(2);
        if (read(c, buf, hdr) != (ssize_t)hdr) _exit(3);
        buf[hdr] = '\0';
        if (!strstr(buf, "create_session") || !strstr(buf, "ansmoun")) _exit(4);
        const char *ok = "{\"type\":\"response\",\"success\":true,\"next\":\"session\"}";
        uint32_t len = (uint32_t)strlen(ok);
        if (write(c, &len, 4) != 4) _exit(5);
        if (write(c, ok, len) != (ssize_t)len) _exit(6);
        sleep(2);
        _exit(0);
    }
    CHECK(pid > 0);

    int fd = lane_greetd_connect();
    CHECK(fd >= 0);
    CHECK(lane_greetd_create_session(fd, "ansmoun") == 0);
    char json[LANE_GREETD_MAX];
    CHECK(lane_greetd_recv(fd, json, sizeof json, 2000) == 0);
    lane_greetd_response r;
    CHECK(lane_greetd_parse(json, &r) == 0);
    CHECK(r.success == 1);
    CHECK(strcmp(r.next, "session") == 0);

    close(fd);
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    close(srv);
    unlink(path);

    setenv("GREETD_SOCK", "/tmp/lane-inexistente-greetd", 1);
    CHECK(lane_greetd_connect() == -1);
    return 0;
}

static int test_start_session_without_reply(void)
{
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) return 1;

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return 1;
    }

    if (pid == 0) {
        close(fds[0]);
        char buf[LANE_GREETD_MAX];
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(1);
        if (!strstr(buf, "create_session")) _exit(2);

        const char *ok = "{\"type\":\"response\",\"success\":true,\"next\":\"session\"}";
        if (lane_greetd_send_json(fds[1], ok) != 0) _exit(3);
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(4);
        if (!strstr(buf, "start_session") || !strstr(buf, "startx") ||
            strstr(buf, "env")) _exit(5);
        close(fds[1]);
        _exit(0);
    }

    close(fds[1]);
    lane_greeter g;
    memset(&g, 0, sizeof g);
    lane_lineedit_reset(&g.user);
    lane_lineedit_reset(&g.pass);
    const char *user = "ansmoun";
    for (size_t i = 0; user[i]; i++) lane_lineedit_push(&g.user, user[i]);

    char cmd[256] = {0};
    int rc = lane_greeter_try_login(&g, fds[0], cmd, sizeof cmd);
    close(fds[0]);

    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(rc == 0);
    CHECK(strcmp(cmd, "startx") == 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}

int main(void)
{
    test_parse();
    test_lineedit();
    if (test_roundtrip() != 0) n_fail += 100;
    if (test_start_session_without_reply() != 0) n_fail += 100;

    if (n_fail) {
        fprintf(stderr, "test_greetd: %d FALLAS\n", n_fail);
        return 1;
    }
    printf("test_greetd: TODO OK\n");
    return 0;
}
