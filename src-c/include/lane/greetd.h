#ifndef LANE_GREETD_H
#define LANE_GREETD_H

#include <stddef.h>

#define LANE_GREETD_MAX 2048

int lane_greetd_connect(void);
int lane_greetd_send_json(int fd, const char *json);
int lane_greetd_create_session(int fd, const char *username);
int lane_greetd_post_auth_response(int fd, const char *response);
int lane_greetd_start_session_argv(int fd, const char *const argv[], size_t argc,
                                   const char *const envp[], size_t envc);
int lane_greetd_start_session(int fd, const char *cmd, const char *env);
int lane_greetd_cancel_session(int fd);
int lane_greetd_recv(int fd, char *buf, size_t cap, int timeout_ms);

typedef struct {
    char type[32];
    int success;
    char error[256];
    char error_type[64];
    char auth_message_type[32];
    char auth_message[256];
} lane_greetd_response;

int lane_greetd_parse(const char *json, lane_greetd_response *out);

typedef struct {
    char buf[256];
    int len;
} lane_lineedit;

void lane_lineedit_reset(lane_lineedit *e);
int lane_lineedit_push(lane_lineedit *e, char c);
int lane_lineedit_push_utf8(lane_lineedit *e, const char *text);
int lane_lineedit_backspace(lane_lineedit *e);
const char *lane_lineedit_text(const lane_lineedit *e);

#endif
