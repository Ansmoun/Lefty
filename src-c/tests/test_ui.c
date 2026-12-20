#include "lane/greeter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n_fail = 0;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FALLA: %s (%s:%d)\n", #cond, __FILE__, __LINE__); n_fail++; } } while (0)

int main(void)
{
    lane_greeter selection;
    memset(&selection, 0, sizeof selection);
    selection.nmonitors = 2;
    snprintf(selection.monitors[0].name, sizeof selection.monitors[0].name, "lower");
    selection.monitors[0].y = 600;
    selection.monitors[0].h = 600;
    snprintf(selection.monitors[1].name, sizeof selection.monitors[1].name, "upper");
    selection.monitors[1].y = 0;
    selection.monitors[1].h = 600;
    unsetenv("LEFTY_MONITOR");
    CHECK(lane_greeter_select_monitor(&selection) == 1);
    setenv("LEFTY_MONITOR", "lower", 1);
    CHECK(lane_greeter_select_monitor(&selection) == 0);
    unsetenv("LEFTY_MONITOR");

    lane_greeter g;
    if (lane_greeter_open(&g, NULL) != 0) {
        printf("test_ui: SKIP (sin servidor X)\n");
        return 0;
    }
    CHECK(g.draw.w > 0 && g.draw.h > 0);
    CHECK(g.back.surface != NULL && g.back.cr != NULL);
    CHECK(g.draw.surface != NULL && g.draw.cr != NULL);
    CHECK(g.back.w == g.draw.w && g.back.h == g.draw.h);
    CHECK(g.back.surface != g.draw.surface);
    CHECK(g.nmonitors > 0);
    CHECK(g.current_monitor >= 0 && g.current_monitor < g.nmonitors);
    if (!getenv("LEFTY_SIZE")) {
        lane_greeter_monitor *m = &g.monitors[g.current_monitor];
        CHECK(g.xw.w == m->w && g.xw.h == m->h);
        CHECK(g.window_x == m->x && g.window_y == m->y);
    }
    CHECK(g.editor != NULL);
    CHECK(g.focus_pass == 1);
    CHECK(lane_entry_focused(g.editor) == 1);

    lane_greeter_draw(&g);
    CHECK(g.has_frame == 1);
    CHECK(g.pass_rect[2] == 240);
    CHECK(g.go_rect[2] == 26);

    cairo_surface_flush(g.back.surface);
    int stride = cairo_image_surface_get_stride(g.back.surface);
    CHECK(stride > 0);
    if (stride > 0) {
        size_t bytes = (size_t)stride * (size_t)g.back.h;
        unsigned char *snapshot = malloc(bytes);
        CHECK(snapshot != NULL);
        if (snapshot) {
            memcpy(snapshot, cairo_image_surface_get_data(g.back.surface), bytes);
            lane_greeter_expose(&g, 0, 0, g.back.w, g.back.h);
            cairo_surface_flush(g.back.surface);
            CHECK(memcmp(snapshot, cairo_image_surface_get_data(g.back.surface), bytes) == 0);
            free(snapshot);
        }
    }

    lane_entry_set_text(g.editor, "");
    lane_greeter_key(&g, 'k', "k");
    lane_greeter_key(&g, 'e', "e");
    CHECK(strcmp(lane_entry_text(g.editor), "ke") == 0);
    CHECK(strcmp(g.pass.buf, "ke") == 0);
    lane_greeter_key(&g, 0xff08, NULL);
    CHECK(strcmp(lane_entry_text(g.editor), "k") == 0);

    lane_greeter_key(&g, 0xf1, "\xc3\xb1");
    CHECK(strcmp(lane_entry_text(g.editor), "k\xc3\xb1") == 0);
    lane_greeter_key(&g, 0xff08, NULL);
    CHECK(strcmp(lane_entry_text(g.editor), "k") == 0);

    lane_greeter_key_mod(&g, 'a', "a", XCB_MOD_MASK_CONTROL);
    CHECK(g.editor->sel_start == 0 && g.editor->sel_end == g.editor->len);
    lane_greeter_key(&g, 'x', "x");
    CHECK(strcmp(lane_entry_text(g.editor), "x") == 0);

    CHECK(lane_greeter_key(&g, 0xff09, NULL) == 0);
    CHECK(g.focus_pass == 0);
    lane_lineedit_reset(&g.user);
    lane_greeter_key(&g, 'u', "u");
    lane_greeter_key(&g, 's', "s");
    CHECK(strcmp(lane_lineedit_text(&g.user), "us") == 0);
    CHECK(lane_greeter_key(&g, 0xff09, NULL) == 0);
    CHECK(g.focus_pass == 1);

    lane_greeter_draw(&g);
    int pass_x = (int)(g.pass_rect[0] + g.pass_rect[2] / 2);
    int pass_y = (int)(g.pass_rect[1] + g.pass_rect[3] / 2);
    lane_greeter_mouse(&g, pass_x, pass_y, 1, 1);
    CHECK(g.focus_pass == 1);
    int eye_x = (int)(g.eye_rect[0] + g.eye_rect[2] / 2);
    int eye_y = (int)(g.eye_rect[1] + g.eye_rect[3] / 2);
    int old_mask = g.pass_mask;
    lane_greeter_mouse(&g, eye_x, eye_y, 1, 1);
    CHECK(g.pass_mask != old_mask);
    lane_greeter_mouse(&g, eye_x, eye_y, 1, 1);
    CHECK(g.pass_mask == old_mask);

    if (g.nsessions > 1) {
        int target = g.current_session == 0 ? 1 : 0;
        double *r = g.session_rects[target];
        lane_greeter_mouse(&g, (int)(r[0] + r[2] / 2), (int)(r[1] + r[3] / 2), 1, 1);
        CHECK(g.current_session == target);
    }
    double *go = g.go_rect;
    CHECK(lane_greeter_mouse(&g, (int)(go[0] + go[2] / 2),
                             (int)(go[1] + go[3] / 2), 1, 1) == 1);

    CHECK(lane_greeter_key(&g, 0xff0d, NULL) == 1);
    CHECK(lane_greeter_key(&g, 0xff1b, NULL) == 2);
    CHECK(lane_entry_text(g.editor)[0] == '\0');

    lane_lineedit_reset(&g.user);
    lane_lineedit_push(&g.user, 'u');
    int cmdr = lane_greeter_try_login(&g, -1, (char[256]){0}, 256);
    CHECK(cmdr == -1);
    CHECK(strstr(g.status, "sin greetd") != NULL);
    CHECK(lane_greeter_resize(&g, 800, 500) == 0);
    CHECK(g.back.w == 800 && g.back.h == 500);
    lane_greeter_close(&g);

    lane_greeter real;
    CHECK(lane_greeter_open_ex(&real, NULL, 1) == 0);
    if (real.xw.c) {
        xcb_get_window_attributes_cookie_t cookie =
            xcb_get_window_attributes(real.xw.c, real.xw.win);
        xcb_get_window_attributes_reply_t *attributes =
            xcb_get_window_attributes_reply(real.xw.c, cookie, NULL);
        CHECK(attributes != NULL && attributes->override_redirect == 1);
        free(attributes);
    }
    lane_greeter_close(&real);

    if (n_fail) {
        fprintf(stderr, "test_ui: %d FALLAS\n", n_fail);
        return 1;
    }
    printf("test_ui: TODO OK\n");
    return 0;
}
