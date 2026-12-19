#include "lane/greeter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int n_fail = 0;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FALLA: %s (%s:%d)\n", #cond, __FILE__, __LINE__); n_fail++; } } while (0)

int main(void)
{
    lane_greeter g;
    if (lane_greeter_open(&g, NULL) != 0) {
        printf("test_ui: SKIP (sin servidor X)\n");
        return 0;
    }
    CHECK(g.draw.w > 0 && g.draw.h > 0);
    CHECK(g.xw.w == g.xw.screen->width_in_pixels);
    CHECK(g.xw.h == g.xw.screen->height_in_pixels);

    xcb_get_window_attributes_cookie_t attr_cookie =
        xcb_get_window_attributes(g.xw.c, g.xw.win);
    xcb_get_window_attributes_reply_t *attr =
        xcb_get_window_attributes_reply(g.xw.c, attr_cookie, NULL);
    CHECK(attr != NULL);
    if (attr) {
        CHECK((attr->your_event_mask & XCB_EVENT_MASK_KEY_PRESS) != 0);
        free(attr);
    }

    xcb_get_input_focus_cookie_t focus_cookie = xcb_get_input_focus(g.xw.c);
    xcb_get_input_focus_reply_t *focus =
        xcb_get_input_focus_reply(g.xw.c, focus_cookie, NULL);
    CHECK(focus != NULL);
    if (focus) {
        CHECK(focus->focus == g.xw.win);
        free(focus);
    }

    CHECK(strcmp(lane_lineedit_text(&g.user), "") == 0);
    CHECK(g.focus_pass == 0);

    lane_greeter_key(&g, 'u', "u");
    lane_greeter_key(&g, 's', "s");
    lane_greeter_key(&g, 'e', "e");
    lane_greeter_key(&g, 'r', "r");
    CHECK(strcmp(lane_lineedit_text(&g.user), "user") == 0);
    CHECK(strcmp(lane_lineedit_text(&g.pass), "") == 0);

    CHECK(lane_greeter_key(&g, 0xff09, NULL) == 0);
    CHECK(g.focus_pass == 1);
    lane_greeter_key(&g, 'k', "k");
    lane_greeter_key(&g, 'e', "e");
    CHECK(strcmp(lane_lineedit_text(&g.pass), "ke") == 0);
    lane_greeter_key(&g, 0xff08, NULL);
    CHECK(strcmp(lane_lineedit_text(&g.pass), "k") == 0);

    lane_greeter_key(&g, 0xff1b, NULL);
    CHECK(g.focus_pass == 0);
    CHECK(lane_lineedit_text(&g.user)[0] == '\0');

    CHECK(lane_greeter_key(&g, 0xff0d, NULL) == 1);

    lane_greeter_draw(&g);

    lane_lineedit_reset(&g.user);
    lane_lineedit_push(&g.user, 'u');
    int cmdr = lane_greeter_try_login(&g, -1, (char[256]){0}, 256);
    CHECK(cmdr == -1);
    CHECK(strstr(g.status, "sin greetd") != NULL);

    lane_greeter_close(&g);

    if (n_fail) {
        fprintf(stderr, "test_ui: %d FALLAS\n", n_fail);
        return 1;
    }
    printf("test_ui: TODO OK\n");
    return 0;
}
