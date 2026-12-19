#include "lane/greeter.h"
#include "lane/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include <xcb/xcb.h>

int main(void)
{
    int greetd_fd = lane_greetd_connect();
    if (greetd_fd < 0) {
        LANE_LOGE("lefty", "GREETD_SOCK no disponible");
        return 1;
    }

    lane_greeter g;
    if (lane_greeter_open(&g, NULL) != 0) {
        LANE_LOGE("lefty", "no pude abrir la ventana");
        close(greetd_fd);
        return 1;
    }

    struct xkb_context *kctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *kmap = xkb_keymap_new_from_names(kctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
    struct xkb_state *kstate = kmap ? xkb_state_new(kmap) : NULL;

    lane_greeter_draw(&g);

    xcb_connection_t *c = g.xw.c;
    int running = 1;
    while (running) {
        xcb_generic_event_t *ev = xcb_wait_for_event(c);
        if (!ev) break;
        int type = ev->response_type & 0x7f;
        if (type == XCB_KEY_PRESS) {
            xcb_key_press_event_t *kp = (xcb_key_press_event_t *)ev;
            char text[8] = {0};
            unsigned keysym = 0;
            if (kstate) {
                uint32_t ks = xkb_state_key_get_one_sym(kstate, kp->detail);
                keysym = (unsigned)ks;
                xkb_state_key_get_utf8(kstate, kp->detail, text, sizeof text);
            }
            if (lane_greeter_key(&g, keysym, text)) {
                char cmd[256];
                if (lane_greeter_try_login(&g, greetd_fd, cmd, sizeof cmd) == 0) {
                    close(greetd_fd);
                    greetd_fd = -1;
                    running = 0;
                } else {
                    lane_greeter_draw(&g);
                }
            } else {
                lane_greeter_draw(&g);
            }
        } else if (type == XCB_EXPOSE) {
            xcb_expose_event_t *ee = (xcb_expose_event_t *)ev;
            lane_greeter_expose(&g, ee->x, ee->y, ee->width, ee->height);
        } else if (type == XCB_CLIENT_MESSAGE) {
            running = 0;
        }
        free(ev);
    }

    if (kstate) xkb_state_unref(kstate);
    if (kmap) xkb_keymap_unref(kmap);
    if (kctx) xkb_context_unref(kctx);
    lane_greeter_close(&g);
    if (greetd_fd >= 0) close(greetd_fd);
    return 0;
}
