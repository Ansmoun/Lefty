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
    CHECK(lane_greetd_parse("{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Password: \"}", &r) == 0);
    CHECK(strcmp(r.type, "auth_message") == 0);
    CHECK(strcmp(r.auth_message_type, "secret") == 0);
    CHECK(strcmp(r.auth_message, "Password: ") == 0);
    CHECK(r.success == -1);

    CHECK(lane_greetd_parse("{\"type\":\"success\"}", &r) == 0);
    CHECK(strcmp(r.type, "success") == 0);
    CHECK(r.success == 1);

    CHECK(lane_greetd_parse("{\"type\":\"error\",\"error_type\":\"auth_error\",\"description\":\"login incorrecto\"}", &r) == 0);
    CHECK(r.success == 0);
    CHECK(strcmp(r.error_type, "auth_error") == 0);
    CHECK(strcmp(r.error, "login incorrecto") == 0);

    CHECK(lane_greetd_parse("{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Say \\\"hello\\\"\\n\"}", &r) == 0);
    CHECK(strstr(r.auth_message, "Say \"hello\"") != NULL);
    CHECK(strchr(r.auth_message, '\n') != NULL);

    CHECK(lane_greetd_parse("{\"type\":\"response\",\"success\":true}", &r) == -1);
    CHECK(lane_greetd_parse(NULL, &r) == -1);
    CHECK(lane_greetd_parse("no json", &r) == -1);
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
    CHECK(lane_lineedit_push_utf8(&e, "á") == 0);
    CHECK(strcmp(lane_lineedit_text(&e), "á") == 0);
    CHECK(lane_lineedit_backspace(&e) == 0);
    CHECK(strcmp(lane_lineedit_text(&e), "") == 0);
    for (int i = 0; i < 300; i++) lane_lineedit_push(&e, 'x');
    CHECK(e.len == 255);
    lane_lineedit_reset(&e);
    CHECK(e.len == 0);
}

static int write_full(int fd, const void *buf, size_t len)
{
    const char *p = buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = write(fd, p + got, len - got);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int read_full(int fd, void *buf, size_t len)
{
    char *p = buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = read(fd, p + got, len - got);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int read_message(int fd, char *buf, size_t cap)
{
    uint32_t len = 0;
    if (read_full(fd, &len, sizeof len) != 0) return -1;
    if (len == 0 || (size_t)len >= cap) return -1;
    if (read_full(fd, buf, len) != 0) return -1;
    buf[len] = '\0';
    return 0;
}

static int write_message(int fd, const char *json)
{
    size_t len = strlen(json);
    uint32_t hdr = (uint32_t)len;
    if (write_full(fd, &hdr, sizeof hdr) != 0) return -1;
    return write_full(fd, json, len);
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
        char buf[LANE_GREETD_MAX];
        if (read_message(c, buf, sizeof buf) != 0) _exit(2);
        if (!strstr(buf, "create_session") || !strstr(buf, "ansmoun")) _exit(3);
        if (write_message(c, "{\"type\":\"success\"}") != 0) _exit(4);
        close(c);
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
    CHECK(strcmp(r.type, "success") == 0);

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

static int test_login_flow(void)
{
    setenv("LEFTY_SESSION_CLIENT", "/opt/lane/bin/lane-session-c", 1);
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
        if (!strstr(buf, "create_session") || !strstr(buf, "ansmoun")) _exit(2);
        if (write_message(fds[1], "{\"type\":\"auth_message\",\"auth_message_type\":\"info\",\"auth_message\":\"Starting\"}") != 0) _exit(3);
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(4);
        if (!strstr(buf, "post_auth_message_response") || strstr(buf, "\"response\"")) _exit(5);
        if (write_message(fds[1], "{\"type\":\"auth_message\",\"auth_message_type\":\"secret\",\"auth_message\":\"Password: \"}") != 0) _exit(6);
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(7);
        if (!strstr(buf, "post_auth_message_response") ||
            !strstr(buf, "p\\\"ass\\\\word")) _exit(8);
        if (write_message(fds[1], "{\"type\":\"success\"}") != 0) _exit(9);
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(10);
        if (!strstr(buf, "start_session") ||
            !strstr(buf, "\"cmd\":[\"startx\",\"/opt/lane/bin/lane-session-c\"]") ||
            strstr(buf, "env")) _exit(11);
        usleep(300000);
        close(fds[1]);
        _exit(0);
    }

    close(fds[1]);
    lane_greeter g;
    memset(&g, 0, sizeof g);
    lane_lineedit_reset(&g.user);
    lane_lineedit_reset(&g.pass);
    const char *user = "ansmoun";
    const char *password = "p\"ass\\word";
    for (size_t i = 0; user[i]; i++) lane_lineedit_push(&g.user, user[i]);
    for (size_t i = 0; password[i]; i++) lane_lineedit_push(&g.pass, password[i]);

    char cmd[256] = {0};
    int rc = lane_greeter_try_login(&g, fds[0], cmd, sizeof cmd);
    close(fds[0]);

    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(rc == 0);
    CHECK(strcmp(cmd, "startx /opt/lane/bin/lane-session-c") == 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}

static int test_login_error(void)
{
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) return 1;
    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
        close(fds[0]);
        char buf[LANE_GREETD_MAX];
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(1);
        if (write_message(fds[1], "{\"type\":\"auth_message\",\"auth_message_type\":\"error\",\"auth_message\":\" authentication failed \"}") != 0) _exit(2);
        if (read_message(fds[1], buf, sizeof buf) != 0) _exit(3);
        if (!strstr(buf, "post_auth_message_response") || strstr(buf, "\"response\"")) _exit(4);
        if (write_message(fds[1], "{\"type\":\"error\",\"error_type\":\"auth_error\",\"description\":\"credenciales invalidas\"}") != 0) _exit(5);
        close(fds[1]);
        _exit(0);
    }

    close(fds[1]);
    lane_greeter g;
    memset(&g, 0, sizeof g);
    lane_lineedit_reset(&g.user);
    lane_lineedit_reset(&g.pass);
    lane_lineedit_push(&g.user, 'u');
    char cmd[256] = {0};
    int rc = lane_greeter_try_login(&g, fds[0], cmd, sizeof cmd);
    close(fds[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(rc == -1);
    CHECK(strstr(g.status, "credenciales invalidas") != NULL);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    return 0;
}

int main(void)
{
    test_parse();
    test_lineedit();
    if (test_roundtrip() != 0) n_fail += 100;
    if (test_login_flow() != 0) n_fail += 100;
    if (test_login_error() != 0) n_fail += 100;

    if (n_fail) {
        fprintf(stderr, "test_greetd: %d FALLAS\n", n_fail);
        return 1;
    }
    printf("test_greetd: TODO OK\n");
    return 0;
}
