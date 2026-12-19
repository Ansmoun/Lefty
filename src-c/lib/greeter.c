#include "lane/greeter.h"

#include <stdio.h>
#include <string.h>
#include "lane/log.h"

static lane_color lane_g_bg(void)   { return lane_color_rgba(0.055, 0.066, 0.090, 1.0); }
static lane_color lane_g_fg(void)   { return lane_color_rgba(0.90, 0.90, 0.90, 1.0); }
static lane_color lane_g_accent(void) { return lane_color_rgba(0.42, 0.62, 0.86, 1.0); }

#define LANE_GREETER_FONT "DejaVu Sans 12"

static int lane_greeter_screen_size(const char *disp, int *w, int *h)
{
    xcb_connection_t *c = xcb_connect(disp, NULL);
    if (!c || xcb_connection_has_error(c)) {
        if (c) xcb_disconnect(c);
        return -1;
    }

    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(c));
    if (it.rem == 0) {
        xcb_disconnect(c);
        return -1;
    }

    *w = it.data->width_in_pixels;
    *h = it.data->height_in_pixels;
    xcb_disconnect(c);
    return 0;
}

int lane_greeter_open(lane_greeter *g, const char *disp)
{
    memset(g, 0, sizeof *g);

    int w, h;
    if (lane_greeter_screen_size(disp, &w, &h) != 0) return -1;
    if (lane_xwin_open_geom(&g->xw, disp, 0, 0, w, h,
                            LANE_XWIN_EVENT_INTERACTIVE) != 0) return -1;
    if (lane_draw_init_xcb(&g->draw, &g->xw) != 0) {
        lane_xwin_close(&g->xw);
        return -1;
    }

    xcb_set_input_focus(g->xw.c, XCB_INPUT_FOCUS_POINTER_ROOT,
                        g->xw.win, XCB_CURRENT_TIME);
    xcb_flush(g->xw.c);

    lane_lineedit_reset(&g->user);
    lane_lineedit_reset(&g->pass);
    snprintf(g->status, sizeof g->status, "LANE");
    return 0;
}

static void lane_greeter_draw_field(lane_greeter *g, double x, double y, double w, double h,
                                    const lane_lineedit *e, int focused, int secret)
{
    lane_draw_rect(&g->draw, x, y, w, h, lane_color_rgba(0.13, 0.15, 0.19, 1.0));
    lane_draw_rect_outline(&g->draw, x, y, w, h, focused ? lane_g_accent() : lane_color_rgba(0.3, 0.3, 0.3, 1.0), focused ? 2.0 : 1.0);
    char shown[512];
    if (secret) {
        size_t i;
        for (i = 0; i < (size_t)e->len && i * 10 + 20 < sizeof shown; i++)
            shown[i] = '*';
        shown[i] = '\0';
    } else {
        snprintf(shown, sizeof shown, "%s", e->buf);
    }
    lane_draw_text(&g->draw, x + 10, y + (h - 16) / 2, LANE_GREETER_FONT, lane_g_fg(), shown);
}

void lane_greeter_draw(lane_greeter *g)
{
    int w = g->draw.w, h = g->draw.h;
    lane_draw_clear(&g->draw, lane_g_bg());

    int box_w = 360, box_h = 36;
    int x = (w - box_w) / 2;
    int y = h / 2 - 80;

    double tw = 0, th = 0;
    lane_draw_text_extent(&g->draw, "DejaVu Sans 20", "LANE", &tw, &th);
    lane_draw_text(&g->draw, (w - tw) / 2, y - th - 30, "DejaVu Sans 20", lane_g_accent(), "LANE");

    lane_draw_text(&g->draw, x, y + 4, LANE_GREETER_FONT, lane_g_fg(), "usuario");
    lane_greeter_draw_field(g, x, y + 26, box_w, box_h, &g->user, !g->focus_pass, 0);

    lane_draw_text(&g->draw, x, y + 82, LANE_GREETER_FONT, lane_g_fg(), "clave");
    lane_greeter_draw_field(g, x, y + 104, box_w, box_h, &g->pass, g->focus_pass, 1);

    int by = y + 168;
    lane_draw_rect(&g->draw, x, by, box_w, 40, lane_g_accent());
    double bw = 0;
    lane_draw_text_extent(&g->draw, LANE_GREETER_FONT, "entrar", &bw, NULL);
    lane_draw_text(&g->draw, x + (box_w - bw) / 2, by + 12, LANE_GREETER_FONT, lane_color_rgba(0, 0, 0, 1), "entrar");

    lane_draw_text(&g->draw, x, by + 60, LANE_GREETER_FONT, lane_color_rgba(0.8, 0.5, 0.5, 1), g->status);

    lane_draw_flush_xcb(&g->draw);
}

int lane_greeter_key(lane_greeter *g, unsigned keysym, const char *text)
{
    lane_lineedit *e = g->focus_pass ? &g->pass : &g->user;

    switch (keysym) {
    case 0xff08:
        lane_lineedit_backspace(e);
        break;
    case 0xff09:
        g->focus_pass = !g->focus_pass;
        break;
    case 0xff0d:
        return 1;
    case 0xff1b:
        lane_lineedit_reset(&g->user);
        lane_lineedit_reset(&g->pass);
        g->focus_pass = 0;
        break;
    default:
        if (text && *text && (unsigned char)text[0] >= 32)
            lane_lineedit_push(e, text[0]);
        break;
    }
    return 0;
}

int lane_greeter_try_login(lane_greeter *g, int greetd_fd, char *session_cmd, size_t cap)
{
    if (!g->user.len) {
        snprintf(g->status, sizeof g->status, "falta usuario");
        return -1;
    }
    if (greetd_fd < 0) {
        snprintf(g->status, sizeof g->status, "sin greetd");
        return -1;
    }

    if (lane_greetd_create_session(greetd_fd, lane_lineedit_text(&g->user)) != 0) {
        snprintf(g->status, sizeof g->status, "error de sesión");
        return -1;
    }
    char json[LANE_GREETD_MAX];
    lane_greetd_response resp;
    if (lane_greetd_recv(greetd_fd, json, sizeof json, 5000) != 0 ||
        lane_greetd_parse(json, &resp) != 0 || !resp.success) {
        snprintf(g->status, sizeof g->status, "%s",
                 resp.error[0] ? resp.error : "login rechazado");
        return -1;
    }

    if (!strcmp(resp.next, "password") || !strcmp(resp.next, "authentication")) {
        if (!g->pass.len) {
            snprintf(g->status, sizeof g->status, "falta clave");
            return -1;
        }
        char pre[LANE_GREETD_MAX];
        snprintf(pre, sizeof pre, "{\"type\":\"post_auth_message_response\",\"response\":\"%s\"}", g->pass.buf);
        if (lane_greetd_send_json(greetd_fd, pre) != 0) return -1;
        if (lane_greetd_recv(greetd_fd, json, sizeof json, 5000) != 0 ||
            lane_greetd_parse(json, &resp) != 0 || !resp.success) {
            snprintf(g->status, sizeof g->status, "%s",
                     resp.error[0] ? resp.error : "clave rechazada");
            return -1;
        }
    }

    if (lane_greetd_start_session(greetd_fd, "startx", NULL) != 0) {
        snprintf(g->status, sizeof g->status, "error iniciando sesión");
        return -1;
    }

    snprintf(session_cmd, cap, "%s", "startx");
    return 0;
}

void lane_greeter_close(lane_greeter *g)
{
    lane_draw_finish(&g->draw);
    lane_xwin_close(&g->xw);
}
