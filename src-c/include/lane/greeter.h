#ifndef LANE_GREETER_H
#define LANE_GREETER_H

#include "lane/draw.h"
#include "lane/greetd.h"
#include "lane/xwin.h"

typedef struct {
    lane_xwin xw;
    lane_draw draw;
    lane_draw back;
    lane_lineedit user;
    lane_lineedit pass;
    int focus_pass;
    int has_frame;
    char status[256];
} lane_greeter;

int lane_greeter_open(lane_greeter *g, const char *disp);
void lane_greeter_draw(lane_greeter *g);
void lane_greeter_expose(lane_greeter *g, int x, int y, int w, int h);
int lane_greeter_key(lane_greeter *g, unsigned keysym, const char *text);
void lane_greeter_close(lane_greeter *g);
int lane_greeter_try_login(lane_greeter *g, int greetd_fd, char *session_cmd, size_t cap);

#endif
