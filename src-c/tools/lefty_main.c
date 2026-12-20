#include "lane/greeter.h"
#include "lane/log.h"

#include <errno.h>
#include <poll.h>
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
            "  --layout=...    centered, win10, win8 o gnome\n"
            "  --user=...      usuario inicial\n"
            "  --size=WxH      tamaño en modo standalone\n"
            "  --monitor=...   salida RandR para el greeter\n"
            "  --session-client=...  cliente usado por startx\n",
            prog);
}

static int option_value(int argc, char **argv, int *index, const char *prefix,
                        const char **value)
{
    size_t n = strlen(prefix);
    if (!strncmp(argv[*index], prefix, n) && argv[*index][n]) {
        *value = argv[*index] + n;
        return 1;
    }
    if (!strcmp(argv[*index], prefix) && *index + 1 < argc) {
        *value = argv[++*index];
        return 1;
    }
    return 0;
}

static int request_login(lane_greeter *g, int *greetd_fd, int greeter_mode)
{
    if (!greeter_mode) return 0;
    if (*greetd_fd < 0) *greetd_fd = lane_greetd_connect();
    char command[256] = {0};
    int result = lane_greeter_try_login(g, *greetd_fd, command, sizeof command);
    if (result == 0) {
        if (*greetd_fd >= 0) close(*greetd_fd);
        *greetd_fd = -1;
        return 1;
    }
    if (*greetd_fd >= 0) close(*greetd_fd);
    *greetd_fd = -1;
    lane_greeter_draw(g);
    return 0;
}

int main(int argc, char **argv)
{
    int greeter_mode = 1;
    const char *display = NULL;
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
        const char *value = NULL;
        if (option_value(argc, argv, &i, "--display", &value)) {
            display = value;
            continue;
        }
        if (option_value(argc, argv, &i, "--session-client", &value)) {
            if (!*value || setenv("LEFTY_SESSION_CLIENT", value, 1) != 0) {
                fprintf(stderr, "lefty: cliente de sesión inválido\n");
                return 2;
            }
            continue;
        }
        if (option_value(argc, argv, &i, "--layout", &value)) {
            if (setenv("LEFTY_LAYOUT", value, 1) != 0) return 2;
            continue;
        }
        if (option_value(argc, argv, &i, "--user", &value)) {
            if (setenv("LEFTY_USER", value, 1) != 0) return 2;
            continue;
        }
        if (option_value(argc, argv, &i, "--size", &value)) {
            if (setenv("LEFTY_SIZE", value, 1) != 0) return 2;
            continue;
        }
        if (option_value(argc, argv, &i, "--monitor", &value)) {
            if (setenv("LEFTY_MONITOR", value, 1) != 0) return 2;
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
    if (lane_greeter_open_ex(&g, display, greeter_mode) != 0) {
        LANE_LOGE("lefty", "no pude abrir la ventana");
        if (greetd_fd >= 0) close(greetd_fd);
        return 1;
    }

    struct xkb_context *kctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *kmap = kctx ? xkb_keymap_new_from_names(
        kctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    struct xkb_state *kstate = kmap ? xkb_state_new(kmap) : NULL;
    int exit_code = 1;
    int running = 1;
    if (!kstate) {
        LANE_LOGE("lefty", "no pude inicializar xkbcommon");
        goto out;
    }

    lane_greeter_draw(&g);
    xcb_connection_t *c = g.xw.c;
    while (running) {
        xcb_generic_event_t *ev;
        while (running && (ev = xcb_poll_for_event(c)) != NULL) {
            int type = ev->response_type & 0x7f;
            if (type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE) {
                xcb_key_press_event_t *kp = (xcb_key_press_event_t *)ev;
                int pressed = type == XCB_KEY_PRESS;
                if (pressed) {
                    unsigned keysym = 0;
                    char text[64] = {0};
                    xkb_state_update_mask(kstate, kp->state, 0, 0, 0, 0, 0);
                    keysym = (unsigned)xkb_state_key_get_one_sym(kstate, kp->detail);
                    (void)xkb_state_key_get_utf8(kstate, kp->detail, text, sizeof text);
                    xkb_state_update_key(kstate, kp->detail, XKB_KEY_DOWN);
                    int action = lane_greeter_key_mod(&g, keysym, text, kp->state);
                    if (action == 1) {
                        if (request_login(&g, &greetd_fd, greeter_mode)) {
                            running = 0;
                            exit_code = 0;
                        }
                    } else if (action == 2) {
                        running = 0;
                        exit_code = 0;
                    } else {
                        lane_greeter_draw(&g);
                    }
                } else {
                    xkb_state_update_key(kstate, kp->detail, XKB_KEY_UP);
                }
            } else if (type == XCB_BUTTON_PRESS) {
                xcb_button_press_event_t *bp = (xcb_button_press_event_t *)ev;
                if (lane_greeter_mouse(&g, bp->event_x, bp->event_y, bp->detail, 1)) {
                    if (request_login(&g, &greetd_fd, greeter_mode)) {
                        running = 0;
                        exit_code = 0;
                    }
                } else {
                    lane_greeter_draw(&g);
                }
            } else if (type == XCB_MOTION_NOTIFY) {
                xcb_motion_notify_event_t *mp = (xcb_motion_notify_event_t *)ev;
                lane_greeter_motion(&g, mp->event_x, mp->event_y);
            } else if (type == XCB_CONFIGURE_NOTIFY) {
                xcb_configure_notify_event_t *ce = (xcb_configure_notify_event_t *)ev;
                if (ce->window == g.xw.win &&
                    (ce->width != g.xw.w || ce->height != g.xw.h))
                    (void)lane_greeter_resize(&g, ce->width, ce->height);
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
        if (!running) break;

        struct pollfd pfd = {.fd = xcb_get_file_descriptor(c), .events = POLLIN};
        int ready = poll(&pfd, 1, 100);
        if (ready < 0 && errno != EINTR) {
            LANE_LOGE("lefty", "se cerró la conexión X");
            break;
        }
        lane_greeter_tick(&g);
    }

out:
    if (kstate) xkb_state_unref(kstate);
    if (kmap) xkb_keymap_unref(kmap);
    if (kctx) xkb_context_unref(kctx);
    lane_greeter_close(&g);
    if (greetd_fd >= 0) close(greetd_fd);
    return exit_code;
}
