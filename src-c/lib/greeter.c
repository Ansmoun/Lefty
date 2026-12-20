#include "lane/greeter.h"

#include <stdio.h>
#include <stdlib.h>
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
                            LANE_XWIN_EVENT_INTERACTIVE | XCB_EVENT_MASK_KEY_RELEASE) != 0)
        return -1;
    if (lane_draw_init_xcb(&g->draw, &g->xw) != 0) {
        lane_draw_finish(&g->draw);
        lane_xwin_close(&g->xw);
        return -1;
    }
    if (lane_draw_init_image(&g->back, g->draw.w, g->draw.h) != 0) {
        lane_draw_finish(&g->back);
        lane_draw_finish(&g->draw);
        lane_xwin_close(&g->xw);
        return -1;
    }

    lane_lineedit_reset(&g->user);
    lane_lineedit_reset(&g->pass);
    snprintf(g->status, sizeof g->status, "LANE");
    return 0;
}

static void lane_greeter_draw_field(lane_draw *d, double x, double y, double w, double h,
                                    const lane_lineedit *e, int focused, int secret)
{
    lane_draw_rect(d, x, y, w, h, lane_color_rgba(0.13, 0.15, 0.19, 1.0));
    lane_draw_rect_outline(d, x, y, w, h, focused ? lane_g_accent() : lane_color_rgba(0.3, 0.3, 0.3, 1.0), focused ? 2.0 : 1.0);
    char shown[512];
    if (secret) {
        size_t byte = 0, shown_len = 0;
        while (byte < (size_t)e->len && shown_len + 1 < sizeof shown) {
            shown[shown_len++] = '*';
            byte++;
            while (byte < (size_t)e->len &&
                   ((unsigned char)e->buf[byte] & 0xc0U) == 0x80U)
                byte++;
        }
        shown[shown_len] = '\0';
    } else {
        snprintf(shown, sizeof shown, "%s", e->buf);
    }
    lane_draw_text(d, x + 10, y + (h - 16) / 2, LANE_GREETER_FONT, lane_g_fg(), shown);
}

static void lane_greeter_render(lane_greeter *g)
{
    lane_draw *d = &g->back;
    int w = d->w, h = d->h;
    lane_draw_clear(d, lane_g_bg());

    int box_w = 360, box_h = 36;
    int x = (w - box_w) / 2;
    int y = h / 2 - 80;

    double tw = 0, th = 0;
    lane_draw_text_extent(d, "DejaVu Sans 20", "LANE", &tw, &th);
    lane_draw_text(d, (w - tw) / 2, y - th - 30, "DejaVu Sans 20", lane_g_accent(), "LANE");

    lane_draw_text(d, x, y + 4, LANE_GREETER_FONT, lane_g_fg(), "usuario");
    lane_greeter_draw_field(d, x, y + 26, box_w, box_h, &g->user, !g->focus_pass, 0);

    lane_draw_text(d, x, y + 82, LANE_GREETER_FONT, lane_g_fg(), "clave");
    lane_greeter_draw_field(d, x, y + 104, box_w, box_h, &g->pass, g->focus_pass, 1);

    int by = y + 168;
    lane_draw_rect(d, x, by, box_w, 40, lane_g_accent());
    double bw = 0;
    lane_draw_text_extent(d, LANE_GREETER_FONT, "entrar", &bw, NULL);
    lane_draw_text(d, x + (box_w - bw) / 2, by + 12, LANE_GREETER_FONT, lane_color_rgba(0, 0, 0, 1), "entrar");

    lane_draw_text(d, x, by + 60, LANE_GREETER_FONT, lane_color_rgba(0.8, 0.5, 0.5, 1), g->status);
}

static void lane_greeter_present(lane_greeter *g, int x, int y, int w, int h)
{
    if (!g->draw.cr || !g->back.surface) return;

    cairo_surface_flush(g->back.surface);
    cairo_save(g->draw.cr);
    cairo_set_operator(g->draw.cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(g->draw.cr, g->back.surface, 0, 0);
    cairo_new_path(g->draw.cr);
    cairo_rectangle(g->draw.cr, x, y, w, h);
    cairo_clip(g->draw.cr);
    cairo_paint(g->draw.cr);
    cairo_restore(g->draw.cr);
    cairo_surface_flush(g->draw.surface);
    xcb_flush(g->xw.c);
}

void lane_greeter_draw(lane_greeter *g)
{
    if (!g->back.cr) return;
    lane_greeter_render(g);
    g->has_frame = 1;
    lane_greeter_present(g, 0, 0, g->back.w, g->back.h);
}

void lane_greeter_expose(lane_greeter *g, int x, int y, int w, int h)
{
    if (!g->has_frame) {
        lane_greeter_draw(g);
        return;
    }
    lane_greeter_present(g, x, y, w, h);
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
        if (text && *text) lane_lineedit_push_utf8(e, text);
        break;
    }
    return 0;
}

static int lane_greeter_receive(int fd, lane_greetd_response *resp)
{
    char json[LANE_GREETD_MAX];
    memset(resp, 0, sizeof *resp);
    if (lane_greetd_recv(fd, json, sizeof json, 5000) != 0) return -1;
    return lane_greetd_parse(json, resp);
}

static const char *lane_greeter_session_client(void)
{
    const char *client = getenv("LEFTY_SESSION_CLIENT");
    if (client && *client) return client;
    return "/opt/lane/bin/lane-session-c";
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

    for (;;) {
        lane_greetd_response resp;
        if (lane_greeter_receive(greetd_fd, &resp) != 0) {
            snprintf(g->status, sizeof g->status, "respuesta inválida de greetd");
            return -1;
        }

        if (!strcmp(resp.type, "success")) break;
        if (!strcmp(resp.type, "error")) {
            snprintf(g->status, sizeof g->status, "%s",
                     resp.error[0] ? resp.error : "login rechazado");
            return -1;
        }
        if (strcmp(resp.type, "auth_message") != 0) {
            snprintf(g->status, sizeof g->status, "respuesta inválida de greetd");
            return -1;
        }

        const char *auth_response = NULL;
        if (!strcmp(resp.auth_message_type, "secret")) {
            if (!g->pass.len) {
                snprintf(g->status, sizeof g->status, "falta clave");
                return -1;
            }
            auth_response = g->pass.buf;
        } else if (!strcmp(resp.auth_message_type, "visible")) {
            auth_response = g->pass.buf;
        } else if (strcmp(resp.auth_message_type, "info") != 0 &&
                   strcmp(resp.auth_message_type, "error") != 0) {
            snprintf(g->status, sizeof g->status, "%s",
                     resp.auth_message[0] ? resp.auth_message : "autenticación no compatible");
            return -1;
        }
        if (lane_greetd_post_auth_response(greetd_fd, auth_response) != 0) {
            snprintf(g->status, sizeof g->status, "error de autenticación");
            return -1;
        }
        if (!strcmp(resp.auth_message_type, "error") && resp.auth_message[0])
            snprintf(g->status, sizeof g->status, "%s", resp.auth_message);
    }

    const char *client = lane_greeter_session_client();
    const char *argv[] = { "startx", client };
    if (lane_greetd_start_session_argv(greetd_fd, argv, 2, NULL, 0) != 0) {
        snprintf(g->status, sizeof g->status, "error iniciando sesión");
        return -1;
    }

    if (session_cmd && cap)
        snprintf(session_cmd, cap, "startx %s", client);
    return 0;
}

void lane_greeter_close(lane_greeter *g)
{
    lane_draw_finish(&g->back);
    lane_draw_finish(&g->draw);
    lane_xwin_close(&g->xw);
}
