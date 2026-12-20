#ifndef LANE_GREETER_H
#define LANE_GREETER_H

#include <stdint.h>
#include "lane/draw.h"
#include "lane/entry.h"
#include "lane/greetd.h"
#include "lane/xwin.h"

#define LANE_GREETER_MAX_USERS 16
#define LANE_GREETER_MAX_SESSIONS 16
#define LANE_GREETER_MAX_MONITORS 8

typedef enum {
    LANE_GREETER_LAYOUT_CENTERED = 0,
    LANE_GREETER_LAYOUT_WIN10,
    LANE_GREETER_LAYOUT_WIN8,
    LANE_GREETER_LAYOUT_GNOME
} lane_greeter_layout_kind;

typedef struct {
    char id[64];
    char name[128];
} lane_greeter_session;

typedef struct {
    char name[64];
    int x, y, w, h;
    int primary;
} lane_greeter_monitor;

typedef struct {
    lane_xwin xw;
    lane_draw draw;
    lane_draw back;
    lane_lineedit user;
    lane_lineedit pass;
    lane_entry *editor;
    int focus_pass;
    int has_frame;
    char status[256];
    int greeter_mode;
    int window_x;
    int window_y;
    int pass_mask;
    char username[64];
    char users[LANE_GREETER_MAX_USERS][64];
    int nusers;
    int current_user;
    lane_greeter_session sessions[LANE_GREETER_MAX_SESSIONS];
    int nsessions;
    int current_session;
    char layout[16];
    lane_greeter_monitor monitors[LANE_GREETER_MAX_MONITORS];
    int nmonitors;
    int current_monitor;
    lane_color bg;
    lane_color fg;
    lane_color muted;
    lane_color accent;
    lane_color urgent;
    lane_color bg_card;
    lane_color bg_focus;
    lane_color separator;
    cairo_surface_t *avatar;
    cairo_surface_t *eye;
    cairo_surface_t *eye_off;
    cairo_surface_t *power_icons[3];
    cairo_surface_t *session_icons[LANE_GREETER_MAX_SESSIONS];
    char avatar_user[64];
    double pass_rect[4];
    double eye_rect[4];
    double go_rect[4];
    double session_rects[LANE_GREETER_MAX_SESSIONS][4];
    double power_rects[3][4];
    int hover_session;
    int hover_power;
    int hover_go;
    int hover_eye;
    int mouse_x;
    int mouse_y;
    int cursor_phase;
    int clock_minute;
    int configured;
} lane_greeter;

int lane_greeter_open(lane_greeter *g, const char *disp);
int lane_greeter_open_ex(lane_greeter *g, const char *disp, int greeter_mode);
void lane_greeter_draw(lane_greeter *g);
void lane_greeter_tick(lane_greeter *g);
void lane_greeter_expose(lane_greeter *g, int x, int y, int w, int h);
int lane_greeter_resize(lane_greeter *g, int w, int h);
int lane_greeter_key(lane_greeter *g, unsigned keysym, const char *text);
int lane_greeter_key_mod(lane_greeter *g, unsigned keysym, const char *text,
                         uint32_t state);
int lane_greeter_mouse(lane_greeter *g, int x, int y, unsigned button, int pressed);
void lane_greeter_motion(lane_greeter *g, int x, int y);
const char *lane_greeter_current_session_id(const lane_greeter *g);
int lane_greeter_select_monitor(const lane_greeter *g);
void lane_greeter_close(lane_greeter *g);
int lane_greeter_try_login(lane_greeter *g, int greetd_fd, char *session_cmd, size_t cap);

#endif
