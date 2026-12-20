#include "lane/greeter.h"
#include "lane/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include <xcb/xcb.h>

static void usage(FILE *out, const char *prog)
{
    fprintf(out,
            "Uso: %s [--greeter|--standalone] [--display=PANTALLA]\n"
            "  --greeter       autentica contra $GREETD_SOCK (predeterminado)\n"
            "  --standalone    solo interfaz gráfica, sin greetd\n"
            "  --display=...   servidor X para pruebas\n"
            "  --session-client=...  cliente usado por startx\n",
            prog);
}

int main(int argc, char **argv)
{
    int greeter_mode = 1;
    const char *display = NULL;
    const char display_prefix[] = "--display=";
    const char client_prefix[] = "--session-client=";

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage(stdout, argv[0]);
            return 0;
        }
        if (!strcmp(argv[i], "--greeter")) {
            greeter_mode = 1;
            continue;
        }
        if (!strcmp(argv[i], "--standalone")) {
            greeter_mode = 0;
            continue;
        }
        if (!strncmp(argv[i], display_prefix, sizeof display_prefix - 1)) {
            display = argv[i] + sizeof display_prefix - 1;
            continue;
        }
        if (!strcmp(argv[i], "--display") && i + 1 < argc) {
            display = argv[++i];
            continue;
        }
        if (!strncmp(argv[i], client_prefix, sizeof client_prefix - 1)) {
            const char *client = argv[i] + sizeof client_prefix - 1;
            if (!*client || setenv("LEFTY_SESSION_CLIENT", client, 1) != 0) {
                fprintf(stderr, "lefty: cliente de sesión inválido\n");
                return 2;
            }
            continue;
        }
        usage(stderr, argv[0]);
        return 2;
    }

    int greetd_fd = -1;
    if (greeter_mode) {
        greetd_fd = lane_greetd_connect();
        if (greetd_fd < 0) {
            LANE_LOGE("lefty", "GREETD_SOCK no disponible");
            return 1;
        }
    }

    lane_greeter g;
    if (lane_greeter_open(&g, display) != 0) {
        LANE_LOGE("lefty", "no pude abrir la ventana");
        if (greetd_fd >= 0) close(greetd_fd);
        return 1;
    }

    struct xkb_context *kctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *kmap = kctx ? xkb_keymap_new_from_names(
        kctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    struct xkb_state *kstate = kmap ? xkb_state_new(kmap) : NULL;
    int exit_code = 1;
    if (!kstate) {
        LANE_LOGE("lefty", "no pude inicializar xkbcommon");
        goto out;
    }

    lane_greeter_draw(&g);
    xcb_connection_t *c = g.xw.c;
    int running = 1;
    while (running) {
        xcb_generic_event_t *ev = xcb_wait_for_event(c);
        if (!ev) {
            LANE_LOGE("lefty", "se cerró la conexión X");
            break;
        }
        int type = ev->response_type & 0x7f;
        if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE) {
            xcb_key_press_event_t *kp = (xcb_key_press_event_t *)ev;
            int pressed = type == XCB_KEY_PRESS;
            unsigned keysym = 0;
            char text[64] = {0};

            xkb_state_update_mask(kstate, kp->state, 0, 0, 0, 0, 0);
            if (pressed) {
                keysym = (unsigned)xkb_state_key_get_one_sym(kstate, kp->detail);
                (void)xkb_state_key_get_utf8(kstate, kp->detail, text, sizeof text);
                xkb_state_update_key(kstate, kp->detail, XKB_KEY_DOWN);
            } else {
                xkb_state_update_key(kstate, kp->detail, XKB_KEY_UP);
            }

            if (pressed && lane_greeter_key(&g, keysym, text)) {
                if (!greeter_mode) {
                    snprintf(g.status, sizeof g.status, "modo standalone");
                } else {
                    if (greetd_fd < 0 && g.user.len)
                        greetd_fd = lane_greetd_connect();
                    int had_session = greetd_fd >= 0 && g.user.len > 0;
                    char cmd[256] = {0};
                    if (greetd_fd >= 0 &&
                        lane_greeter_try_login(&g, greetd_fd, cmd, sizeof cmd) == 0) {
                        close(greetd_fd);
                        greetd_fd = -1;
                        running = 0;
                        exit_code = 0;
                    } else if (had_session) {
                        close(greetd_fd);
                        greetd_fd = -1;
                    }
                }
                lane_greeter_draw(&g);
            } else if (pressed) {
                lane_greeter_draw(&g);
            }
        } else if (type == XCB_EXPOSE) {
            xcb_expose_event_t *ee = (xcb_expose_event_t *)ev;
            lane_greeter_expose(&g, ee->x, ee->y, ee->width, ee->height);
        } else if (type == XCB_MAP_NOTIFY) {
            xcb_set_input_focus(c, XCB_INPUT_FOCUS_PARENT, g.xw.win,
                                XCB_CURRENT_TIME);
            xcb_flush(c);
        } else if (type == XCB_CLIENT_MESSAGE) {
            running = 0;
            exit_code = 0;
        }
        free(ev);
    }

out:
    if (kstate) xkb_state_unref(kstate);
    if (kmap) xkb_keymap_unref(kmap);
    if (kctx) xkb_context_unref(kctx);
    lane_greeter_close(&g);
    if (greetd_fd >= 0) close(greetd_fd);
    return exit_code;
}
