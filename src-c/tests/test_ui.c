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
    CHECK(g.back.surface != NULL && g.back.cr != NULL);
    CHECK(g.draw.surface != NULL && g.draw.cr != NULL);
    CHECK(g.back.w == g.draw.w && g.back.h == g.draw.h);
    CHECK(g.back.surface != g.draw.surface);

    lane_greeter_draw(&g);
    CHECK(g.has_frame == 1);

    cairo_surface_flush(g.back.surface);
    int stride = cairo_image_surface_get_stride(g.back.surface);
    CHECK(stride > 0);
    if (stride > 0) {
        size_t bytes = (size_t)stride * (size_t)g.back.h;
        unsigned char *snapshot = malloc(bytes);
        CHECK(snapshot != NULL);
        if (snapshot) {
            memcpy(snapshot, cairo_image_surface_get_data(g.back.surface), bytes);
            lane_lineedit_reset(&g.user);
            lane_lineedit_push(&g.user, 'x');
            lane_greeter_expose(&g, 0, 0, g.back.w, g.back.h);
            cairo_surface_flush(g.back.surface);
            CHECK(memcmp(snapshot, cairo_image_surface_get_data(g.back.surface), bytes) == 0);
            free(snapshot);
        }
    }

    lane_lineedit_reset(&g.user);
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
