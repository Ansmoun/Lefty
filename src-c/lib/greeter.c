#include "lane/greeter.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcbext.h>
#include "lane/xsessions.h"

#define GREETER_MAX_PATH 512
#define GREETER_FONT "DejaVu Sans 10"
#define GREETER_NAME_FONT "DejaVu Sans Bold 18"
#define GREETER_CLOCK_FONT "DejaVu Sans Bold 24"
#define GREETER_DATE_FONT "DejaVu Sans 11"

typedef struct {
    char layout[16];
    char palette[64];
    char blacklist[256];
} greeter_config;

typedef struct {
    uint8_t req_type;
    uint8_t randr_type;
    uint16_t length;
    uint32_t window;
} rr_resources_request;

typedef struct {
    uint8_t req_type;
    uint8_t randr_type;
    uint16_t length;
    uint32_t id;
    uint32_t timestamp;
} rr_id_request;

static void copy_string(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    if (!src) src = "";
    snprintf(dst, cap, "%s", src);
}

static int rect_has(const double r[4], int x, int y)
{
    return r[2] > 0 && r[3] > 0 &&
           x >= (int)r[0] && x < (int)(r[0] + r[2]) &&
           y >= (int)r[1] && y < (int)(r[1] + r[3]);
}

static void set_rect(double r[4], double x, double y, double w, double h)
{
    r[0] = x;
    r[1] = y;
    r[2] = w;
    r[3] = h;
}

static int file_readable(const char *path)
{
    return path && *path && access(path, R_OK) == 0;
}

static void trim(char *s)
{
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

static void parse_config_file(const char *path, greeter_config *cfg)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char *hash = strchr(line, '#');
        if (hash) *hash = '\0';
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = line;
        char *value = eq + 1;
        trim(key);
        trim(value);
        if (!strcmp(key, "layout")) copy_string(cfg->layout, sizeof cfg->layout, value);
        else if (!strcmp(key, "palette")) copy_string(cfg->palette, sizeof cfg->palette, value);
        else if (!strcmp(key, "users_blacklist")) copy_string(cfg->blacklist, sizeof cfg->blacklist, value);
    }
    fclose(f);
}

static void load_config(greeter_config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    copy_string(cfg->layout, sizeof cfg->layout, "centered");
    const char *paths[3];
    char home_path[GREETER_MAX_PATH];
    const char *home = getenv("HOME");
    if (home) snprintf(home_path, sizeof home_path, "%s/.config/lefty/config.conf", home);
    paths[0] = getenv("LEFTY_CONFIG");
    paths[1] = "/etc/greetd/lefty.conf";
    paths[2] = home ? home_path : NULL;
    for (int i = 0; i < 3; i++) {
        if (file_readable(paths[i])) {
            parse_config_file(paths[i], cfg);
            break;
        }
    }
}

static lane_color hex_color(const char *hex, lane_color fallback)
{
    lane_color c;
    return lane_color_parse(&c, hex) == 0 ? c : fallback;
}

static void default_theme(lane_greeter *g)
{
    g->bg = hex_color("#1d2021", lane_color_rgba(0.11, 0.13, 0.13, 1));
    g->fg = hex_color("#ebdbb2", lane_color_rgba(0.92, 0.86, 0.70, 1));
    g->accent = hex_color("#d79921", lane_color_rgba(0.84, 0.60, 0.13, 1));
    g->urgent = hex_color("#cc241d", lane_color_rgba(0.80, 0.14, 0.11, 1));
    g->bg_card = hex_color("#282828", lane_color_rgba(0.16, 0.16, 0.16, 1));
    g->bg_focus = hex_color("#3c3836", lane_color_rgba(0.24, 0.22, 0.21, 1));
    g->muted = hex_color("#928374", lane_color_rgba(0.57, 0.51, 0.45, 1));
    g->separator = hex_color("#504945", lane_color_rgba(0.31, 0.29, 0.27, 1));
}

static int palette_section(const char *line)
{
    if (strstr(line, "colors") && strstr(line, "{")) return 1;
    if (strstr(line, "semantic") && strstr(line, "{")) return 2;
    if (strstr(line, "telemetry") && strstr(line, "{")) return 3;
    if (strchr(line, '}')) return 0;
    return -1;
}

static void palette_assignment(lane_greeter *g, int section, char *text)
{
    char *eq = strchr(text, '=');
    if (!eq) return;
    *eq = '\0';
    char *key = text;
    char *value = eq + 1;
    trim(key);
    trim(value);
    char *quote = strchr(value, '"');
    if (!quote) return;
    char *end = strchr(quote + 1, '"');
    if (!end) return;
    *end = '\0';
    const char *hex = quote + 1;
    if (section == 1) {
        if (!strcmp(key, "bg")) g->bg = hex_color(hex, g->bg);
        else if (!strcmp(key, "fg")) g->fg = hex_color(hex, g->fg);
        else if (!strcmp(key, "accent")) g->accent = hex_color(hex, g->accent);
        else if (!strcmp(key, "urgent")) g->urgent = hex_color(hex, g->urgent);
        else if (!strcmp(key, "bg_card")) g->bg_card = hex_color(hex, g->bg_card);
        else if (!strcmp(key, "bg_focus")) g->bg_focus = hex_color(hex, g->bg_focus);
    } else {
        if (!strcmp(key, "muted")) g->muted = hex_color(hex, g->muted);
        else if (!strcmp(key, "separator")) g->separator = hex_color(hex, g->separator);
    }
}

static void parse_palette(lane_greeter *g, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    int section = -1;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        int next = palette_section(line);
        if (next >= 0) {
            section = next;
            continue;
        }
        if (section != 1 && section != 2) continue;
        char *start = line;
        int quoted = 0;
        for (char *p = line;; p++) {
            if (*p == '"') quoted = !quoted;
            if ((*p == ',' && !quoted) || *p == '\0') {
                char delimiter = *p;
                *p = '\0';
                palette_assignment(g, section, start);
                if (!delimiter) break;
                start = p + 1;
            }
        }
    }
    fclose(f);
}

static int find_palette(lane_greeter *g, const greeter_config *cfg)
{
    const char *name = cfg->palette;
    const char *env = getenv("LANETK_PALETTE");
    if (env && *env) name = env;
    if (!name || !*name) return 0;
    char path[GREETER_MAX_PATH];
    if (name[0] == '/') {
        if (!file_readable(name)) return 0;
        parse_palette(g, name);
        return 1;
    }
    const char *dirs[5];
    char home_dir[GREETER_MAX_PATH];
    const char *home = getenv("HOME");
    if (home) snprintf(home_dir, sizeof home_dir, "%s/proyectos/lanetk/palettes", home);
    dirs[0] = getenv("THEME_PALETTES_DIR");
    dirs[1] = "palettes";
    dirs[2] = home ? home_dir : NULL;
    dirs[3] = "/opt/lanetk/palettes";
    dirs[4] = NULL;
    for (int i = 0; i < 4; i++) {
        if (!dirs[i] || !*dirs[i]) continue;
        snprintf(path, sizeof path, "%s/%s.lua", dirs[i], name);
        if (file_readable(path)) {
            parse_palette(g, path);
            return 1;
        }
    }
    return 0;
}

static void load_shared_palette(lane_greeter *g, const greeter_config *cfg)
{
    const char *env_palette = getenv("LANETK_PALETTE");
    if (env_palette && *env_palette) {
        greeter_config temporary = *cfg;
        copy_string(temporary.palette, sizeof temporary.palette, env_palette);
        if (find_palette(g, &temporary)) return;
    }
    if (*cfg->palette && find_palette(g, cfg)) return;
    const char *home = getenv("HOME");
    if (!home) return;
    char path[GREETER_MAX_PATH];
    snprintf(path, sizeof path, "%s/.config/lane/config.lua", home);
    FILE *shared = fopen(path, "r");
    int found = 0;
    if (shared) {
        char line[1024];
        while (fgets(line, sizeof line, shared)) {
            char *eq = strchr(line, '=');
            if (!eq || !strstr(line, "palette")) continue;
            char *value = eq + 1;
            char *quote = strchr(value, '"');
            if (!quote) continue;
            char *end = strchr(quote + 1, '"');
            if (!end) continue;
            *end = '\0';
            greeter_config temporary = *cfg;
            copy_string(temporary.palette, sizeof temporary.palette, quote + 1);
            found = find_palette(g, &temporary);
            break;
        }
        fclose(shared);
    }
    if (found) return;
    snprintf(path, sizeof path, "%s/.config/lane/palette", home);
    if (file_readable(path)) {
        FILE *f = fopen(path, "r");
        char name[64] = {0};
        if (f) {
            if (fgets(name, sizeof name, f)) trim(name);
            fclose(f);
        }
        if (*name) {
            greeter_config temporary = *cfg;
            copy_string(temporary.palette, sizeof temporary.palette, name);
            find_palette(g, &temporary);
        }
    }
}

static int allowed_shell(const char *shell)
{
    static const char *const shells[] = {
        "/bin/bash", "/usr/bin/bash", "/bin/sh", "/usr/bin/sh",
        "/bin/zsh", "/usr/bin/zsh", "/bin/dash", "/usr/bin/dash",
        "/bin/fish", "/usr/bin/fish"
    };
    for (size_t i = 0; i < sizeof shells / sizeof shells[0]; i++)
        if (!strcmp(shell, shells[i])) return 1;
    return 0;
}

static int user_blacklisted(const char *name, const char *list)
{
    if (!strcmp(name, "greeter") || !strcmp(name, "nobody")) return 1;
    if (!list || !*list) return 0;
    char copy[256];
    copy_string(copy, sizeof copy, list);
    char *save = NULL;
    for (char *item = strtok_r(copy, ",", &save); item; item = strtok_r(NULL, ",", &save)) {
        trim(item);
        if (!strcmp(item, name)) return 1;
    }
    return 0;
}

static int user_compare(const void *a, const void *b)
{
    const char *const *left = a;
    const char *const *right = b;
    return strcasecmp(*left, *right);
}

static int find_user(const lane_greeter *g, const char *name)
{
    if (!name) return -1;
    for (int i = 0; i < g->nusers; i++)
        if (!strcmp(g->users[i], name)) return i;
    return -1;
}

static void read_last_user(char *out, size_t cap)
{
    out[0] = '\0';
    FILE *f = fopen("/var/lib/lefty/last-user", "r");
    if (!f) return;
    if (fgets(out, (int)cap, f)) trim(out);
    fclose(f);
}

static void load_users(lane_greeter *g, const greeter_config *cfg)
{
    char names[LANE_GREETER_MAX_USERS][64];
    int count = 0;
    FILE *f = fopen("/etc/passwd", "r");
    if (f) {
        char line[1024];
        while (fgets(line, sizeof line, f) && count < LANE_GREETER_MAX_USERS) {
            char *fields[7];
            char *p = line;
            int valid = 1;
            for (int i = 0; i < 6; i++) {
                fields[i] = p;
                char *colon = strchr(p, ':');
                if (!colon) {
                    valid = 0;
                    break;
                }
                *colon = '\0';
                p = colon + 1;
            }
            if (!valid) continue;
            fields[6] = p;
            trim(fields[6]);
            char *end = NULL;
            long uid = strtol(fields[2], &end, 10);
            if (!end || *end || uid < 1000 || uid >= 60000 ||
                !allowed_shell(fields[6]) || user_blacklisted(fields[0], cfg->blacklist))
                continue;
            copy_string(names[count], sizeof names[count], fields[0]);
            count++;
        }
        fclose(f);
    }
    qsort(names, (size_t)count, sizeof names[0], user_compare);
    for (int i = 0; i < count; i++) copy_string(g->users[i], sizeof g->users[i], names[i]);
    g->nusers = count;

    const char *requested = getenv("LEFTY_USER");
    int explicit_user = requested && *requested;
    if (!explicit_user) requested = getenv("USER");
    int selected = find_user(g, requested);
    if (!explicit_user && selected < 0) {
        char last[64];
        read_last_user(last, sizeof last);
        selected = find_user(g, last);
    }
    if (!explicit_user && selected < 0 && count > 0) selected = 0;
    if (selected >= 0) copy_string(g->username, sizeof g->username, g->users[selected]);
    else if (requested && *requested) copy_string(g->username, sizeof g->username, requested);
    else copy_string(g->username, sizeof g->username, "user");
    g->current_user = selected;
}

static void load_saved_session(lane_greeter *g)
{
    const char *home = getenv("HOME");
    if (!home || g->nsessions <= 0) return;
    char saved[64] = {0};
    char path[GREETER_MAX_PATH];
    snprintf(path, sizeof path, "%s/.config/lanetk/session.conf", home);
    FILE *f = fopen(path, "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            char *key = line;
            char *value = eq + 1;
            trim(key);
            trim(value);
            if (strcmp(key, "wm")) continue;
            char *quote = strchr(value, '"');
            if (quote) {
                char *end = strchr(quote + 1, '"');
                if (end) *end = '\0';
                copy_string(saved, sizeof saved, quote + 1);
            } else copy_string(saved, sizeof saved, value);
            break;
        }
        fclose(f);
    }
    if (!*saved) {
        snprintf(path, sizeof path, "%s/.config/lane/wm", home);
        f = fopen(path, "r");
        if (f) {
            if (fgets(saved, sizeof saved, f)) trim(saved);
            fclose(f);
        }
    }
    for (int i = 0; i < g->nsessions; i++)
        if (!strcmp(g->sessions[i].id, saved)) {
            g->current_session = i;
            return;
        }
}

static void load_sessions(lane_greeter *g)
{
    lane_xsession_list *list = lane_xsessions_list();
    if (!list) {
        g->nsessions = 0;
        g->current_session = -1;
        return;
    }
    int count = list->n < LANE_GREETER_MAX_SESSIONS ? list->n : LANE_GREETER_MAX_SESSIONS;
    for (int i = 0; i < count; i++) {
        copy_string(g->sessions[i].id, sizeof g->sessions[i].id, list->items[i].id);
        copy_string(g->sessions[i].name, sizeof g->sessions[i].name, list->items[i].name);
    }
    g->nsessions = count;
    g->current_session = count > 0 ? 0 : -1;
    lane_xsessions_free(list);
    load_saved_session(g);
}

static void resolve_icons_dir(char *out, size_t cap)
{
    out[0] = '\0';
    const char *env = getenv("LANETK_ICONS_DIR");
    char probe[GREETER_MAX_PATH];
    if (env && *env) {
        snprintf(probe, sizeof probe, "%s/32/tab-eye.png", env);
        if (file_readable(probe)) {
            copy_string(out, cap, env);
            return;
        }
    }
    const char *home = getenv("HOME");
    if (home) {
        snprintf(probe, sizeof probe, "%s/proyectos/lanetk/icons-png/32/tab-eye.png", home);
        if (file_readable(probe)) {
            snprintf(out, cap, "%s/proyectos/lanetk/icons-png", home);
            return;
        }
    }
    if (file_readable("/opt/lefty/share/icons-png/32/tab-eye.png"))
        copy_string(out, cap, "/opt/lefty/share/icons-png");
    else if (file_readable("/opt/lanetk/icons-png/32/tab-eye.png"))
        copy_string(out, cap, "/opt/lanetk/icons-png");
}

static cairo_surface_t *load_icon(const char *dir, const char *size, const char *name)
{
    if (!dir || !*dir) return NULL;
    char path[GREETER_MAX_PATH];
    snprintf(path, sizeof path, "%s/%s/%s", dir, size, name);
    return file_readable(path) ? lane_draw_load_png(path) : NULL;
}

static void load_avatar(lane_greeter *g)
{
    if (!strcmp(g->avatar_user, g->username)) return;
    if (g->avatar) cairo_surface_destroy(g->avatar);
    g->avatar = NULL;
    copy_string(g->avatar_user, sizeof g->avatar_user, g->username);
    char path[GREETER_MAX_PATH];
    snprintf(path, sizeof path, "/var/lib/AccountsService/icons/%s", g->username);
    if (file_readable(path)) g->avatar = lane_draw_load_png(path);
    if (!g->avatar) {
        snprintf(path, sizeof path, "/home/%s/.face", g->username);
        if (file_readable(path)) g->avatar = lane_draw_load_png(path);
    }
    if (!g->avatar) {
        snprintf(path, sizeof path, "/home/%s/.face.icon", g->username);
        if (file_readable(path)) g->avatar = lane_draw_load_png(path);
    }
}

static uint16_t read16(const unsigned char *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int16_t read16s(const unsigned char *p)
{
    return (int16_t)read16(p);
}

static void *raw_randr_request(xcb_connection_t *c, uint8_t opcode,
                               const void *request, size_t request_len)
{
    struct iovec vectors[4];
    memset(vectors, 0, sizeof vectors);
    vectors[2].iov_base = (void *)request;
    vectors[2].iov_len = request_len;
    xcb_protocol_request_t description;
    memset(&description, 0, sizeof description);
    description.count = 1;
    description.opcode = opcode;
    unsigned int sequence = xcb_send_request(c, 0, vectors + 2, &description);
    if (!sequence) return NULL;
    return xcb_wait_for_reply(c, sequence, NULL);
}

static int randr_monitors(xcb_connection_t *c, xcb_window_t root,
                          lane_greeter_monitor *out, int max)
{
    xcb_query_extension_cookie_t query = xcb_query_extension(c, 5, "RANDR");
    xcb_query_extension_reply_t *extension = xcb_query_extension_reply(c, query, NULL);
    if (!extension) return 0;
    uint8_t opcode = extension->major_opcode;
    free(extension);
    if (!opcode) return 0;

    rr_resources_request resources_request = {
        .req_type = opcode, .randr_type = 25, .length = 2, .window = root
    };
    unsigned char *resources = raw_randr_request(c, opcode, &resources_request,
                                                  sizeof resources_request);
    if (!resources) return 0;
    size_t resources_len = 32 + (size_t)read32(resources + 4) * 4;
    if (resources_len < 32) {
        free(resources);
        return 0;
    }
    uint16_t ncrtcs = read16(resources + 16);
    uint16_t noutputs = read16(resources + 18);
    uint32_t config_timestamp = read32(resources + 12);
    size_t outputs_offset = 32 + (size_t)ncrtcs * 4;
    if (outputs_offset + (size_t)noutputs * 4 > resources_len) {
        free(resources);
        return 0;
    }

    int count = 0;
    for (int i = 0; i < noutputs && count < max; i++) {
        uint32_t output = read32(resources + outputs_offset + (size_t)i * 4);
        rr_id_request output_request = {
            .req_type = opcode, .randr_type = 9, .length = 3,
            .id = output, .timestamp = config_timestamp
        };
        unsigned char *info = raw_randr_request(c, opcode, &output_request,
                                                 sizeof output_request);
        if (!info) continue;
        size_t info_len = 36 + (size_t)read32(info + 4) * 4;
        if (info[1] != 0 || info[24] != 0 || read32(info + 12) == 0 || info_len < 36) {
            free(info);
            continue;
        }
        uint32_t crtc = read32(info + 12);
        uint16_t icrtcs = read16(info + 26);
        uint16_t imodes = read16(info + 28);
        uint16_t clones = read16(info + 32);
        uint16_t name_len = read16(info + 34);
        size_t name_offset = 36 + (size_t)icrtcs * 4 + (size_t)imodes * 4 + (size_t)clones * 4;
        if (name_offset + name_len > info_len) name_len = 0;

        rr_id_request crtc_request = {
            .req_type = opcode, .randr_type = 20, .length = 3,
            .id = crtc, .timestamp = read32(info + 8)
        };
        unsigned char *crtc_info = raw_randr_request(c, opcode, &crtc_request,
                                                      sizeof crtc_request);
        if (crtc_info && crtc_info[1] == 0) {
            int x = read16s(crtc_info + 12);
            int y = read16s(crtc_info + 14);
            int w = read16(crtc_info + 16);
            int h = read16(crtc_info + 18);
            if (w > 0 && h > 0) {
                lane_greeter_monitor *m = &out[count];
                memset(m, 0, sizeof *m);
                if (name_len > 0) {
                    size_t n = name_len < sizeof m->name - 1 ? name_len : sizeof m->name - 1;
                    memcpy(m->name, info + name_offset, n);
                    m->name[n] = '\0';
                } else snprintf(m->name, sizeof m->name, "output-%u", output);
                m->x = x;
                m->y = y;
                m->w = w;
                m->h = h;
                m->primary = count == 0;
                count++;
            }
        }
        free(crtc_info);
        free(info);
    }
    free(resources);
    return count;
}

int lane_greeter_select_monitor(const lane_greeter *g)
{
    if (g->nmonitors <= 0) return -1;
    const char *wanted = getenv("LEFTY_MONITOR");
    if (wanted && *wanted) {
        for (int i = 0; i < g->nmonitors; i++)
            if (!strcmp(g->monitors[i].name, wanted)) return i;
    }
    int selected = 0;
    for (int i = 1; i < g->nmonitors; i++) {
        const lane_greeter_monitor *a = &g->monitors[i];
        const lane_greeter_monitor *b = &g->monitors[selected];
        if (a->y < b->y || (a->y == b->y && a->x < b->x)) selected = i;
    }
    return selected;
}

static int init_window_draw(lane_greeter *g)
{
    xcb_visualtype_t *visual = lane_xwin_visual(&g->xw);
    if (!visual) return -1;
    g->draw.surface = cairo_xcb_surface_create(g->xw.c, g->xw.win, visual,
                                                g->xw.w, g->xw.h);
    if (cairo_surface_status(g->draw.surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(g->draw.surface);
        g->draw.surface = NULL;
        return -1;
    }
    g->draw.cr = cairo_create(g->draw.surface);
    if (cairo_status(g->draw.cr) != CAIRO_STATUS_SUCCESS) {
        cairo_destroy(g->draw.cr);
        g->draw.cr = NULL;
        cairo_surface_destroy(g->draw.surface);
        g->draw.surface = NULL;
        return -1;
    }
    g->draw.w = g->xw.w;
    g->draw.h = g->xw.h;
    lane_draw_setup_pango(&g->draw);
    if (lane_draw_init_image(&g->back, g->xw.w, g->xw.h) != 0) {
        lane_draw_finish(&g->draw);
        return -1;
    }
    return 0;
}

static void sync_password(lane_greeter *g)
{
    if (!g->editor) return;
    const char *text = lane_entry_text(g->editor);
    copy_string(g->pass.buf, sizeof g->pass.buf, text);
    g->pass.len = (int)strlen(g->pass.buf);
    g->focus_pass = lane_entry_focused(g->editor);
}

static void clear_password(lane_greeter *g)
{
    if (g->editor) lane_entry_set_text(g->editor, "");
    else lane_lineedit_reset(&g->pass);
    sync_password(g);
}

static void set_status(lane_greeter *g, const char *text)
{
    copy_string(g->status, sizeof g->status, text ? text : "");
}

static void update_clock(char *clock, size_t clock_cap, char *date, size_t date_cap)
{
    time_t now = time(NULL);
    struct tm tm_value;
    localtime_r(&now, &tm_value);
    static const char *const days[] = {
        "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
    };
    static const char *const months[] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    strftime(clock, clock_cap, "%H:%M", &tm_value);
    snprintf(date, date_cap, "%s, %02d de %s", days[tm_value.tm_wday],
             tm_value.tm_mday, months[tm_value.tm_mon]);
}

static void text_centered(lane_draw *d, double cx, double y, const char *font,
                          lane_color color, const char *text)
{
    double width = 0;
    lane_draw_text_width(d, font, text, &width);
    lane_draw_text(d, cx - width / 2, y, font, color, text);
}

static void text_box(lane_draw *d, double x, double y, double w, double h,
                     const char *font, lane_color color, const char *text,
                     int centered)
{
    double tw = 0, th = 0;
    lane_draw_text_extent(d, font, text, &tw, &th);
    double tx = centered ? x + (w - tw) / 2 : x;
    double ty = y + (h - th) / 2;
    int clip = tw > w || th > h;
    if (clip) {
        cairo_save(d->cr);
        cairo_rectangle(d->cr, x, y, w, h);
        cairo_clip(d->cr);
    }
    lane_draw_text(d, tx, ty, font, color, text);
    if (clip) cairo_restore(d->cr);
}

static void draw_avatar(lane_greeter *g, double x, double y, double size)
{
    lane_draw *d = &g->back;
    double cx = x + size / 2;
    double cy = y + size / 2;
    double outer = size / 2 - 1;
    double inner = size / 2 - 3;
    lane_draw_circle(d, cx, cy, outer, g->accent);
    cairo_save(d->cr);
    lane_draw_circle_clip(d, cx, cy, inner);
    if (g->avatar) {
        double sw = cairo_image_surface_get_width(g->avatar);
        double sh = cairo_image_surface_get_height(g->avatar);
        if (sw > 0 && sh > 0) {
            double target = inner * 2;
            double scale = target / sw > target / sh ? target / sw : target / sh;
            lane_draw_surface(d, g->avatar, cx - sw * scale / 2,
                              cy - sh * scale / 2, sw * scale, sh * scale);
        }
    } else {
        lane_draw_rect(d, cx - inner, cy - inner, inner * 2, inner * 2, g->bg_card);
        char initial[8] = "?";
        if (g->username[0]) {
            initial[0] = (char)toupper((unsigned char)g->username[0]);
            initial[1] = '\0';
        }
        char font[64];
        snprintf(font, sizeof font, "DejaVu Sans Bold %d", (int)(size * 60 / 140));
        double initial_w = 0, initial_h = 0;
        lane_draw_text_extent(d, font, initial, &initial_w, &initial_h);
        lane_draw_text(d, cx - initial_w / 2, cy - initial_h / 2, font,
                       lane_color_rgba(0.9, 0.9, 0.9, 1), initial);
    }
    cairo_restore(d->cr);
}

static size_t utf8_next(const char *s, size_t pos)
{
    if (!s[pos]) return pos;
    unsigned char c = (unsigned char)s[pos];
    size_t n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 :
               (c & 0xf8) == 0xf0 ? 4 : 1;
    return pos + n;
}

static size_t utf8_count_range(const char *s, size_t start, size_t end)
{
    size_t count = 0;
    size_t p = start;
    while (p < end && s[p]) {
        size_t next = utf8_next(s, p);
        if (next > end) next = end;
        p = next;
        count++;
    }
    return count;
}

static char *masked_text(const lane_entry *e)
{
    size_t count = utf8_count_range(lane_entry_text(e), 0, (size_t)e->len);
    char *out = malloc(count * 3 + 1);
    if (!out) return NULL;
    for (size_t i = 0; i < count; i++) memcpy(out + i * 3, "\xe2\x97\x8f", 3);
    out[count * 3] = '\0';
    return out;
}

static double display_width(lane_draw *d, const lane_entry *e, size_t start, size_t end)
{
    if (end <= start) return 0;
    if (!e->mask) {
        char *part = strndup(lane_entry_text(e) + start, end - start);
        if (!part) return 0;
        double width = 0;
        lane_draw_text_width(d, e->font_desc, part, &width);
        free(part);
        return width;
    }
    size_t count = utf8_count_range(lane_entry_text(e), start, end);
    double width = 0;
    lane_draw_text_width(d, e->font_desc, "\xe2\x97\x8f", &width);
    return width * (double)count;
}

static void draw_editor(lane_greeter *g)
{
    lane_entry *e = g->editor;
    if (!e) return;
    lane_draw *d = &g->back;
    double x = g->pass_rect[0], y = g->pass_rect[1];
    double w = g->pass_rect[2], h = g->pass_rect[3];
    lane_draw_rounded_rect(d, x, y, w, h, 5, e->color_bg);
    lane_draw_rounded_rect_outline(d, x + 0.5, y + 0.5, w - 1, h - 1, 5,
                                   e->color_border, 1);

    char *masked = e->mask ? masked_text(e) : NULL;
    const char *display = e->mask ? (masked ? masked : lane_entry_text(e)) : lane_entry_text(e);
    const char *shown = *display ? display : e->placeholder ? e->placeholder : "";
    lane_color color = *display ? e->color_text : e->color_placeholder;

    if (e->sel_start >= 0 && e->sel_end > e->sel_start) {
        double xs = x + e->padding_x + display_width(d, e, 0, (size_t)e->sel_start);
        double xe = x + e->padding_x + display_width(d, e, 0, (size_t)e->sel_end);
        lane_draw_rect(d, xs, y + 2, xe - xs, h - 4, e->color_selection);
    }

    double tw = 0, th = 0;
    lane_draw_text_extent(d, e->font_desc, shown, &tw, &th);
    cairo_save(d->cr);
    cairo_rectangle(d->cr, x, y, w, h);
    cairo_clip(d->cr);
    lane_draw_text(d, x + e->padding_x, y + (h - th) / 2,
                   e->font_desc, color, shown);
    if (lane_entry_focused(e) && g->cursor_phase == 0) {
        double before = display_width(d, e, 0, (size_t)e->cursor_pos);
        double cursor_h = th + 4;
        if (cursor_h > h - 4) cursor_h = h - 4;
        lane_draw_rect(d, x + e->padding_x + before, y + (h - cursor_h) / 2,
                       1.5, cursor_h, e->color_cursor);
    }
    cairo_restore(d->cr);
    free(masked);

    double eye_size = 14;
    set_rect(g->eye_rect, x + w - e->padding_x - eye_size,
             y + e->padding_y, eye_size, h - e->padding_y * 2);
    cairo_save(d->cr);
    cairo_rectangle(d->cr, g->eye_rect[0], g->eye_rect[1],
                    g->eye_rect[2], g->eye_rect[3]);
    cairo_clip(d->cr);
    cairo_surface_t *icon = e->mask ? g->eye : g->eye_off;
    if (icon) lane_draw_surface(d, icon, g->eye_rect[0], g->eye_rect[1],
                                eye_size, eye_size);
    else text_centered(d, g->eye_rect[0] + eye_size / 2, g->eye_rect[1],
                       GREETER_FONT, e->color_text, e->mask ? "◉" : "○");
    cairo_restore(d->cr);
}

static void draw_go(lane_greeter *g)
{
    lane_draw *d = &g->back;
    double x = g->go_rect[0], y = g->go_rect[1], w = g->go_rect[2], h = g->go_rect[3];
    lane_color bg = g->hover_go ? g->accent : lane_color_rgba(0.20, 0.20, 0.26, 1);
    lane_draw_rounded_rect(d, x, y, w, h, 5, bg);
    lane_draw_rounded_rect_outline(d, x + 0.5, y + 0.5, w - 1, h - 1, 5,
                                   lane_color_rgba(0.45, 0.45, 0.55, 1), 1);
    text_centered(d, x + w / 2, y + (h - 17) / 2,
                  "DejaVu Sans Bold 12", g->fg, "→");
}

static void draw_input(lane_greeter *g, double x, double y)
{
    set_rect(g->pass_rect, x, y, 240, 25);
    set_rect(g->go_rect, x + 246, y, 26, 25);
    draw_editor(g);
    draw_go(g);
}

static void draw_error(lane_greeter *g, double y)
{
    if (g->status[0]) text_box(&g->back, 0, y, g->back.w, 19,
                               GREETER_FONT, g->urgent, g->status, 1);
}

static void draw_sessions(lane_greeter *g, double x, double y, double width,
                          double height, int right_align)
{
    if (g->nsessions <= 0) return;
    double expanded[LANE_GREETER_MAX_SESSIONS];
    double collapsed = 20 + 22;
    double total_expanded = 0;
    for (int i = 0; i < g->nsessions; i++) {
        double text_width = 0;
        lane_draw_text_width(&g->back, GREETER_FONT, g->sessions[i].name, &text_width);
        expanded[i] = collapsed + 8 + text_width;
        total_expanded += expanded[i] + (i ? 2 : 0);
    }
    double dock_width = width > 0 ? width : total_expanded;
    double current_total = 0;
    for (int i = 0; i < g->nsessions; i++)
        current_total += (g->hover_session == i ? expanded[i] : collapsed) + (i ? 2 : 0);
    double cx = right_align ? x + dock_width - current_total : x + (dock_width - current_total) / 2;
    for (int i = 0; i < g->nsessions; i++) {
        double w = g->hover_session == i ? expanded[i] : collapsed;
        double h = height > 0 ? height : 44;
        set_rect(g->session_rects[i], cx, y, w, h);
        int selected = i == g->current_session;
        lane_color bg = selected ? g->accent : g->hover_session == i ? g->bg_focus : g->bg_card;
        lane_color fg = selected ? g->bg : g->hover_session == i ? g->fg : g->muted;
        lane_draw_rounded_rect(&g->back, cx, y, w, h, h / 2,
                               lane_color_rgba(bg.r, bg.g, bg.b, selected ? 1 : 0.6));
        double icon_x = cx + 10;
        double icon_y = y + (h - 22) / 2;
        if (g->session_icons[i]) {
            lane_draw_surface_tinted(&g->back, g->session_icons[i], icon_x, icon_y,
                                     22, 22, fg);
        } else {
            text_centered(&g->back, icon_x + 11, icon_y + 3, GREETER_FONT, fg,
                          g->sessions[i].name[0] ? (char[]){g->sessions[i].name[0], 0} : "?");
        }
        if (g->hover_session == i) {
            double tw = 0, th = 0;
            lane_draw_text_extent(&g->back, GREETER_FONT, g->sessions[i].name, &tw, &th);
            cairo_save(g->back.cr);
            cairo_rectangle(g->back.cr, cx + collapsed - 4, y, w - collapsed + 4, h);
            cairo_clip(g->back.cr);
            lane_draw_text(&g->back, cx + 40, y + (h - th) / 2,
                           GREETER_FONT, fg, g->sessions[i].name);
            cairo_restore(g->back.cr);
        }
        cx += w + 2;
    }
}

static void draw_power(lane_greeter *g, double x, double y, double cell_width)
{
    static const char *const fallback[] = {"⏻", "⟲", "☾"};
    for (int i = 0; i < 3; i++) {
        double cx = x + i * (cell_width + 4);
        set_rect(g->power_rects[i], cx, y, cell_width, 40);
        lane_color color = g->hover_power == i ?
                           lane_color_rgba(0.95, 0.95, 0.95, 1) :
                           lane_color_rgba(0.6, 0.6, 0.65, 1);
        double icon_x = cx + (cell_width - 28) / 2;
        double icon_y = y + 6;
        if (g->power_icons[i])
            lane_draw_surface_tinted(&g->back, g->power_icons[i], icon_x, icon_y, 28, 28, color);
        else
            text_centered(&g->back, cx + cell_width / 2, y + 5,
                          "DejaVu Sans 20", color, fallback[i]);
    }
}

static void draw_centered_clock(lane_greeter *g)
{
    char clock[32], date[128];
    update_clock(clock, sizeof clock, date, sizeof date);
    double width = 0, date_width = 0;
    lane_draw_text_width(&g->back, GREETER_CLOCK_FONT, clock, &width);
    lane_draw_text_width(&g->back, GREETER_DATE_FONT, date, &date_width);
    text_box(&g->back, 12, 35, width, 38, GREETER_CLOCK_FONT, g->fg, clock, 0);
    text_box(&g->back, 12 + width + 12, 35, date_width, 38,
             GREETER_DATE_FONT, g->muted, date, 0);
}

static void draw_centered(lane_greeter *g)
{
    int w = g->back.w, h = g->back.h;
    int card_h = h < 463 ? h : 463;
    int card_y = (h - card_h) / 2;
    lane_draw_rounded_rect(&g->back, 0, card_y, w, card_h, 0,
                           lane_color_rgba(g->bg_card.r, g->bg_card.g, g->bg_card.b, 0.92));
    int content_y = card_y + 32;
    draw_avatar(g, (w - 140) / 2.0, content_y, 140);
    content_y += 160;
    text_box(&g->back, 0, content_y, w, 29, GREETER_NAME_FONT, g->fg, g->username, 1);
    content_y += 29 + 28;
    draw_input(g, (w - 272) / 2.0, content_y);
    content_y += 25 + 10;
    draw_error(g, content_y);
    content_y += 19 + 20;
    draw_sessions(g, 0, content_y, w, 44, 0);
    content_y += 44 + 24;
    draw_power(g, (w - 128) / 2.0, content_y, 40);
    draw_centered_clock(g);
}

static void draw_win10(lane_greeter *g)
{
    int w = g->back.w, h = g->back.h;
    int fixed = 273;
    int top = (h - fixed) / 2;
    int y = top;
    draw_avatar(g, (w - 140) / 2.0, y, 140);
    y += 140 + 24;
    text_box(&g->back, 0, y, w, 35, "DejaVu Sans Bold 22", g->fg, g->username, 1);
    y += 35 + 20;
    draw_input(g, (w - 272) / 2.0, y);
    y += 25 + 10;
    draw_error(g, y);

    char clock[32], date[128];
    update_clock(clock, sizeof clock, date, sizeof date);
    text_box(&g->back, 40, h - 120, 420, 60, "DejaVu Sans Thin 56",
             lane_color_rgba(0.98, 0.98, 0.98, 1), clock, 0);
    text_box(&g->back, 40, h - 56, 420, 15, "DejaVu Sans 14", g->fg, date, 0);

    double expanded_total = 0;
    for (int i = 0; i < g->nsessions; i++) {
        double tw = 0;
        lane_draw_text_width(&g->back, GREETER_FONT, g->sessions[i].name, &tw);
        expanded_total += 50 + tw + (i ? 2 : 0);
    }
    draw_sessions(g, w - 24 - expanded_total, 24, expanded_total, 44, 1);
    draw_power(g, w - 160, h - 80, 37);
}

static void draw_win8(lane_greeter *g)
{
    int w = g->back.w, h = g->back.h;
    int center_h = h - 126;
    int fixed = 253;
    int extra = center_h - fixed - 38;
    if (extra < 0) extra = 0;
    int top = 19 + extra * 2 / 5;
    int y = top;
    draw_avatar(g, (w - 140) / 2.0, y, 140);
    y += 140 + 14;
    text_box(&g->back, 0, y, w, 29, GREETER_NAME_FONT, g->fg, g->username, 1);
    y += 29 + 18;
    draw_input(g, (w - 272) / 2.0, y);
    y += 25 + 8;
    draw_error(g, y);

    int bottom_y = center_h;
    draw_sessions(g, 0, bottom_y, w, 44, 0);
    draw_power(g, (w - 128) / 2.0, bottom_y + 58, 40);

    char clock[32], date[128];
    update_clock(clock, sizeof clock, date, sizeof date);
    text_box(&g->back, 0, 40, 700, 150, "DejaVu Sans Thin 96",
             lane_color_rgba(0.98, 0.98, 0.98, 1), clock, 0);
    text_box(&g->back, 0, 194, 700, 26, "DejaVu Sans 16", g->fg, date, 0);
}

static void draw_gnome(lane_greeter *g)
{
    int w = g->back.w, h = g->back.h;
    char clock[32], date[128];
    update_clock(clock, sizeof clock, date, sizeof date);
    double cw = 0, dw = 0;
    lane_draw_text_width(&g->back, "DejaVu Sans 16", clock, &cw);
    lane_draw_text_width(&g->back, GREETER_DATE_FONT, date, &dw);
    double start = (w - cw - 10 - dw) / 2;
    text_box(&g->back, start, 12, cw, 26, "DejaVu Sans 16", g->fg, clock, 0);
    text_box(&g->back, start + cw + 10, 12, dw, 26, GREETER_DATE_FONT, g->fg, date, 0);

    int card_h = h < 433 ? h - 48 : 433;
    int available = h - 48 - card_h;
    int extra = available - 38;
    if (extra < 0) extra = 0;
    int card_y = 48 + 19 + extra * 3 / 5;
    lane_draw_rounded_rect(&g->back, 0, card_y, w, card_h, 8,
                           lane_color_rgba(g->bg_card.r, g->bg_card.g, g->bg_card.b, 0.92));
    int y = card_y + 28;
    draw_avatar(g, (w - 140) / 2.0, y, 140);
    y += 140 + 16;
    text_box(&g->back, 0, y, w, 29, GREETER_NAME_FONT, g->fg, g->username, 1);
    y += 29 + 22;
    draw_input(g, (w - 272) / 2.0, y);
    y += 25 + 8;
    draw_error(g, y);
    y += 19 + 16;
    draw_sessions(g, 0, y, w, 44, 0);
    y += 44 + 18;
    draw_power(g, (w - 128) / 2.0, y, 40);
}

static void lane_greeter_render(lane_greeter *g)
{
    lane_draw_clear(&g->back, g->bg);
    memset(g->pass_rect, 0, sizeof g->pass_rect);
    memset(g->eye_rect, 0, sizeof g->eye_rect);
    memset(g->go_rect, 0, sizeof g->go_rect);
    memset(g->session_rects, 0, sizeof g->session_rects);
    memset(g->power_rects, 0, sizeof g->power_rects);
    if (!strcmp(g->layout, "win10")) draw_win10(g);
    else if (!strcmp(g->layout, "win8")) draw_win8(g);
    else if (!strcmp(g->layout, "gnome")) draw_gnome(g);
    else draw_centered(g);
}

static void present(lane_greeter *g, int x, int y, int w, int h)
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

int lane_greeter_open_ex(lane_greeter *g, const char *disp, int greeter_mode)
{
    memset(g, 0, sizeof *g);
    g->greeter_mode = greeter_mode;
    g->pass_mask = 1;
    g->hover_session = -1;
    g->hover_power = -1;
    g->hover_go = 0;
    g->hover_eye = 0;
    g->current_session = -1;
    default_theme(g);
    greeter_config cfg;
    load_config(&cfg);
    load_shared_palette(g, &cfg);
    copy_string(g->layout, sizeof g->layout, cfg.layout);
    const char *forced_layout = getenv("LEFTY_LAYOUT");
    if (forced_layout && *forced_layout) copy_string(g->layout, sizeof g->layout, forced_layout);
    if (strcmp(g->layout, "centered") && strcmp(g->layout, "win10") &&
        strcmp(g->layout, "win8") && strcmp(g->layout, "gnome"))
        copy_string(g->layout, sizeof g->layout, "centered");

    xcb_connection_t *probe = xcb_connect(disp, NULL);
    if (!probe || xcb_connection_has_error(probe)) {
        if (probe) xcb_disconnect(probe);
        return -1;
    }
    xcb_screen_iterator_t screen = xcb_setup_roots_iterator(xcb_get_setup(probe));
    if (!screen.rem) {
        xcb_disconnect(probe);
        return -1;
    }
    g->nmonitors = randr_monitors(probe, screen.data->root,
                                  g->monitors, LANE_GREETER_MAX_MONITORS);
    if (g->nmonitors <= 0) {
        g->nmonitors = 1;
        snprintf(g->monitors[0].name, sizeof g->monitors[0].name, "screen");
        g->monitors[0].w = screen.data->width_in_pixels;
        g->monitors[0].h = screen.data->height_in_pixels;
        g->monitors[0].primary = 1;
    }
    xcb_disconnect(probe);
    g->current_monitor = lane_greeter_select_monitor(g);
    lane_greeter_monitor *monitor = &g->monitors[g->current_monitor];
    int x = monitor->x, y = monitor->y, w = monitor->w, h = monitor->h;
    g->window_x = x;
    g->window_y = y;
    const char *size = getenv("LEFTY_SIZE");
    if (!greeter_mode && size) {
        int sw = 0, sh = 0;
        if (sscanf(size, "%dx%d", &sw, &sh) == 2 && sw > 0 && sh > 0) {
            w = sw;
            h = sh;
            x = 0;
            y = 0;
        }
    }
    g->window_x = x;
    g->window_y = y;
    if (lane_xwin_open_geom(&g->xw, disp, x, y, w, h,
                            LANE_XWIN_EVENT_INTERACTIVE | XCB_EVENT_MASK_BUTTON_RELEASE) != 0)
        return -1;
    if (greeter_mode) {
        uint32_t override_redirect = 1;
        xcb_change_window_attributes(g->xw.c, g->xw.win,
                                     XCB_CW_OVERRIDE_REDIRECT, &override_redirect);
        uint32_t geometry[] = {(uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h};
        xcb_configure_window(g->xw.c, g->xw.win,
                             XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
                             XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
                             geometry);
        xcb_map_window(g->xw.c, g->xw.win);
    }
    if (init_window_draw(g) != 0) {
        lane_greeter_close(g);
        return -1;
    }

    lane_lineedit_reset(&g->user);
    lane_lineedit_reset(&g->pass);
    load_users(g, &cfg);
    copy_string(g->user.buf, sizeof g->user.buf, g->username);
    g->user.len = (int)strlen(g->user.buf);
    load_sessions(g);
    load_avatar(g);

    char icons[GREETER_MAX_PATH];
    resolve_icons_dir(icons, sizeof icons);
    g->eye = load_icon(icons, "32", "tab-eye.png");
    g->eye_off = load_icon(icons, "32", "tab-eye-off.png");
    const char *const power_names[] = {"power.png", "reboot.png", "suspend.png"};
    for (int i = 0; i < 3; i++) {
        char path[GREETER_MAX_PATH + 128];
        snprintf(path, sizeof path, "%s/88/logout/%s", icons, power_names[i]);
        g->power_icons[i] = file_readable(path) ? lane_draw_load_png(path) : NULL;
    }
    for (int i = 0; i < g->nsessions; i++) {
        char id[64];
        copy_string(id, sizeof id, g->sessions[i].id);
        for (char *p = id; *p; p++) *p = (char)tolower((unsigned char)*p);
        char name[80];
        snprintf(name, sizeof name, "%s.png", id);
        g->session_icons[i] = load_icon(icons, "88/sessions", name);
        if (!g->session_icons[i]) g->session_icons[i] = load_icon(icons, "88/sessions", "default.png");
    }

    g->editor = lane_entry_new(GREETER_FONT);
    if (!g->editor) {
        lane_greeter_close(g);
        return -1;
    }
    lane_entry_set_placeholder(g->editor, "Contrasena");
    lane_entry_set_mask(g->editor, g->pass_mask);
    lane_entry_set_padding(g->editor, 8, 3);
    lane_entry_set_colors(g->editor, g->fg, g->accent, g->bg_focus, g->separator);
    g->editor->color_placeholder = g->muted;
    g->editor->has_placeholder_color = 1;
    g->editor->corner_radius = 5;
    lane_entry_set_focused(g->editor, 1);
    g->focus_pass = 1;
    g->configured = 1;
    set_status(g, "");
    return 0;
}

int lane_greeter_open(lane_greeter *g, const char *disp)
{
    return lane_greeter_open_ex(g, disp, 0);
}

void lane_greeter_draw(lane_greeter *g)
{
    if (!g->back.cr) return;
    lane_greeter_render(g);
    g->has_frame = 1;
    g->clock_minute = (int)(time(NULL) / 60);
    present(g, 0, 0, g->back.w, g->back.h);
}

void lane_greeter_tick(lane_greeter *g)
{
    if (!g->back.cr) return;
    if (!g->has_frame) {
        lane_greeter_draw(g);
        return;
    }
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int phase = (int)((now.tv_sec * 2 + now.tv_nsec / 500000000L) % 2);
    int minute = (int)(time(NULL) / 60);
    int clock_changed = minute != g->clock_minute;
    int cursor_changed = phase != g->cursor_phase;
    if (!clock_changed && !cursor_changed) return;
    g->cursor_phase = phase;
    lane_greeter_render(g);
    if (clock_changed) {
        if (!strcmp(g->layout, "win10")) present(g, 0, g->back.h - 160, 500, 160);
        else if (!strcmp(g->layout, "win8")) present(g, 0, 0, 700, 240);
        else if (!strcmp(g->layout, "gnome")) present(g, 0, 0, g->back.w, 48);
        else present(g, 0, 0, 500, 100);
    }
    if (cursor_changed && g->pass_rect[2] > 0)
        present(g, (int)g->pass_rect[0], (int)g->pass_rect[1],
                (int)g->pass_rect[2], (int)g->pass_rect[3]);
    g->clock_minute = minute;
}

void lane_greeter_expose(lane_greeter *g, int x, int y, int w, int h)
{
    if (!g->has_frame) {
        lane_greeter_draw(g);
        return;
    }
    present(g, x, y, w, h);
}

int lane_greeter_resize(lane_greeter *g, int w, int h)
{
    if (w <= 0 || h <= 0 || (w == g->xw.w && h == g->xw.h)) return 0;
    lane_draw_finish(&g->back);
    lane_draw_finish(&g->draw);
    g->xw.w = w;
    g->xw.h = h;
    g->has_frame = 0;
    if (init_window_draw(g) != 0) return -1;
    lane_greeter_draw(g);
    return 0;
}

static uint32_t first_codepoint(const char *text)
{
    if (!text || !*text) return 0;
    const unsigned char *p = (const unsigned char *)text;
    size_t len = strlen(text);
    if (p[0] < 0x80) return p[0];
    if (len >= 2 && (p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80)
        return ((uint32_t)(p[0] & 0x1f) << 6) | (uint32_t)(p[1] & 0x3f);
    if (len >= 3 && (p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 &&
        (p[2] & 0xc0) == 0x80)
        return ((uint32_t)(p[0] & 0x0f) << 12) | ((uint32_t)(p[1] & 0x3f) << 6) |
               (uint32_t)(p[2] & 0x3f);
    if (len >= 4 && (p[0] & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 &&
        (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80)
        return ((uint32_t)(p[0] & 7) << 18) | ((uint32_t)(p[1] & 0x3f) << 12) |
               ((uint32_t)(p[2] & 0x3f) << 6) | (uint32_t)(p[3] & 0x3f);
    return p[0];
}

int lane_greeter_key(lane_greeter *g, unsigned keysym, const char *text)
{
    return lane_greeter_key_mod(g, keysym, text, 0);
}

int lane_greeter_key_mod(lane_greeter *g, unsigned keysym, const char *text,
                         uint32_t state)
{
    if ((state & XCB_MOD_MASK_CONTROL) && (keysym == 'a' || keysym == 'A')) {
        if (g->focus_pass && g->editor) {
            lane_entry_select_all(g->editor);
            sync_password(g);
        }
        return 0;
    }
    if (keysym == 0xff0d) return 1;
    if (keysym == 0xff1b) {
        clear_password(g);
        set_status(g, "");
        if (!g->greeter_mode) return 2;
        return 0;
    }
    if (keysym == 0xff09) {
        g->focus_pass = !g->focus_pass;
        lane_entry_set_focused(g->editor, g->focus_pass);
        return 0;
    }
    if (g->focus_pass && g->editor) {
        uint32_t unicode = first_codepoint(text);
        lane_entry_key(g->editor, keysym, unicode);
        sync_password(g);
    } else {
        switch (keysym) {
        case 0xff08: lane_lineedit_backspace(&g->user); break;
        default:
            if (text && *text) lane_lineedit_push_utf8(&g->user, text);
            break;
        }
        copy_string(g->username, sizeof g->username, g->user.buf);
    }
    return 0;
}

static void focus_password(lane_greeter *g)
{
    g->focus_pass = 1;
    if (g->editor) lane_entry_set_focused(g->editor, 1);
    if (!g->xw.c) return;
    xcb_set_input_focus(g->xw.c, XCB_INPUT_FOCUS_PARENT, g->xw.win, XCB_CURRENT_TIME);
    xcb_flush(g->xw.c);
}

static void position_cursor(lane_greeter *g, int x)
{
    lane_entry *e = g->editor;
    if (!e) return;
    double relative = x - (g->pass_rect[0] + e->padding_x);
    size_t best = 0;
    double best_distance = 1000000;
    for (size_t p = 0; p <= (size_t)e->len;) {
        double width = display_width(&g->back, e, 0, p);
        double distance = relative - width;
        if (distance < 0) distance = -distance;
        if (distance < best_distance) {
            best_distance = distance;
            best = p;
        }
        if (p == (size_t)e->len) break;
        p = utf8_next(lane_entry_text(e), p);
    }
    e->cursor_pos = (int)best;
    lane_entry_clear_selection(e);
}

static void power_action(const char *action)
{
    char command[128];
    snprintf(command, sizeof command, "loginctl %s >/dev/null 2>&1 &", action);
    int result = system(command);
    (void)result;
}

int lane_greeter_mouse(lane_greeter *g, int x, int y, unsigned button, int pressed)
{
    if (!pressed) return 0;
    g->mouse_x = x;
    g->mouse_y = y;
    if (button == 1 && rect_has(g->eye_rect, x, y)) {
        g->pass_mask = !g->pass_mask;
        lane_entry_set_mask(g->editor, g->pass_mask);
        focus_password(g);
        return 0;
    }
    if (button == 1 && rect_has(g->go_rect, x, y)) return 1;
    for (int i = 0; i < g->nsessions; i++) {
        if (button == 1 && rect_has(g->session_rects[i], x, y)) {
            g->current_session = i;
            return 0;
        }
    }
    for (int i = 0; i < 3; i++) {
        if (button == 1 && rect_has(g->power_rects[i], x, y)) {
            static const char *const actions[] = {"poweroff", "reboot", "suspend"};
            power_action(actions[i]);
            return 0;
        }
    }
    if (rect_has(g->pass_rect, x, y)) {
        focus_password(g);
        position_cursor(g, x);
    }
    return 0;
}

void lane_greeter_motion(lane_greeter *g, int x, int y)
{
    int session = -1;
    int power = -1;
    for (int i = 0; i < g->nsessions; i++)
        if (rect_has(g->session_rects[i], x, y)) session = i;
    for (int i = 0; i < 3; i++)
        if (rect_has(g->power_rects[i], x, y)) power = i;
    int go = rect_has(g->go_rect, x, y) ? 1 : 0;
    int eye = rect_has(g->eye_rect, x, y) ? 1 : 0;
    if (session != g->hover_session || power != g->hover_power ||
        go != g->hover_go || eye != g->hover_eye) {
        g->hover_session = session;
        g->hover_power = power;
        g->hover_go = go;
        g->hover_eye = eye;
        lane_greeter_draw(g);
    }
    g->mouse_x = x;
    g->mouse_y = y;
}

const char *lane_greeter_current_session_id(const lane_greeter *g)
{
    if (g->current_session < 0 || g->current_session >= g->nsessions) return NULL;
    return g->sessions[g->current_session].id;
}

static int receive_response(int fd, lane_greetd_response *resp)
{
    char json[LANE_GREETD_MAX];
    memset(resp, 0, sizeof *resp);
    if (lane_greetd_recv(fd, json, sizeof json, 5000) != 0) return -1;
    return lane_greetd_parse(json, resp);
}

static const char *session_client(void)
{
    const char *client = getenv("LEFTY_SESSION_CLIENT");
    if (client && *client) return client;
    return "/opt/lane/bin/lane-session-c";
}

static void record_success(lane_greeter *g)
{
    FILE *f = NULL;
    if (g->username[0]) {
        f = fopen("/var/lib/lefty/last-user", "w");
        if (f) {
            fprintf(f, "%s\n", g->username);
            fclose(f);
        }
    }
    const char *session = lane_greeter_current_session_id(g);
    if (!session) return;
    f = fopen("/tmp/lane-wm-choice", "w");
    if (f) {
        fprintf(f, "%s\n", session);
        fclose(f);
    }
}

int lane_greeter_try_login(lane_greeter *g, int greetd_fd, char *session_cmd, size_t cap)
{
    if (!g->username[0] && !g->user.len) {
        set_status(g, "falta usuario");
        return -1;
    }
    if (greetd_fd < 0) {
        set_status(g, "sin greetd");
        return -1;
    }
    const char *username = g->user.len ? lane_lineedit_text(&g->user) : g->username;
    if (lane_greetd_create_session(greetd_fd, username) != 0) {
        set_status(g, "error de sesión");
        return -1;
    }
    for (;;) {
        lane_greetd_response resp;
        if (receive_response(greetd_fd, &resp) != 0) {
            set_status(g, "respuesta inválida de greetd");
            return -1;
        }
        if (!strcmp(resp.type, "success")) break;
        if (!strcmp(resp.type, "error")) {
            set_status(g, resp.error[0] ? resp.error : "login rechazado");
            clear_password(g);
            focus_password(g);
            return -1;
        }
        if (strcmp(resp.type, "auth_message") != 0) {
            set_status(g, "respuesta inválida de greetd");
            return -1;
        }
        const char *auth_response = NULL;
        if (!strcmp(resp.auth_message_type, "secret") ||
            !strcmp(resp.auth_message_type, "visible")) {
            const char *password = g->editor ? lane_entry_text(g->editor) : g->pass.buf;
            if (!password[0]) {
                set_status(g, "falta clave");
                return -1;
            }
            auth_response = password;
        } else if (strcmp(resp.auth_message_type, "info") != 0 &&
                   strcmp(resp.auth_message_type, "error") != 0) {
            set_status(g, resp.auth_message[0] ? resp.auth_message : "autenticación no compatible");
            return -1;
        }
        if (lane_greetd_post_auth_response(greetd_fd, auth_response) != 0) {
            set_status(g, "error de autenticación");
            return -1;
        }
        if (!strcmp(resp.auth_message_type, "error") && resp.auth_message[0]) {
            set_status(g, resp.auth_message);
            clear_password(g);
        }
    }
    const char *session = lane_greeter_current_session_id(g);
    if (g->configured && !session) {
        set_status(g, "No hay sesiones disponibles");
        return -1;
    }
    copy_string(g->username, sizeof g->username, username);
    record_success(g);
    const char *client = session_client();
    const char *argv[] = {"startx", client};
    size_t argc = client && *client ? 2 : 1;
    if (lane_greetd_start_session_argv(greetd_fd, argv, argc, NULL, 0) != 0) {
        set_status(g, "error iniciando sesión");
        return -1;
    }
    if (session_cmd && cap) {
        if (argc == 2) snprintf(session_cmd, cap, "startx %s", client);
        else copy_string(session_cmd, cap, "startx");
    }
    set_status(g, "");
    return 0;
}

void lane_greeter_close(lane_greeter *g)
{
    if (g->editor) {
        lane_entry_free(g->editor);
        g->editor = NULL;
    }
    if (g->avatar) cairo_surface_destroy(g->avatar);
    if (g->eye) cairo_surface_destroy(g->eye);
    if (g->eye_off) cairo_surface_destroy(g->eye_off);
    for (int i = 0; i < 3; i++)
        if (g->power_icons[i]) cairo_surface_destroy(g->power_icons[i]);
    for (int i = 0; i < LANE_GREETER_MAX_SESSIONS; i++)
        if (g->session_icons[i]) cairo_surface_destroy(g->session_icons[i]);
    lane_draw_finish(&g->back);
    lane_draw_finish(&g->draw);
    lane_xwin_close(&g->xw);
}
