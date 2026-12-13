-- Layout "gnome": pantalla de login estilo GNOME Shell.
--
-- Barra superior delgada con reloj + fecha centrados; card flotante
-- centrada (avatar, nombre, input, pills, power) algo por debajo del
-- centro, como el dialogo de desbloqueo de GNOME.

local W = require("lib.widgets")

local M = {}

function M.build(ctx)
    local avatar          = ctx.avatar
    local name_lbl        = ctx.name_lbl
    local pass_input      = ctx.pass_input
    local go_btn          = ctx.go_btn
    local error_lbl       = ctx.error_lbl
    local pills_container = ctx.pills_container
    local power_row       = ctx.power_row
    local theme           = ctx.theme
    local spacer          = ctx.spacer
    local centered        = ctx.centered
    local Card            = ctx.Card

    -- Barra superior: reloj y fecha centrados (Text propios; los del
    -- ctx son de centered y quedan para ese layout).
    local top_clock = W.Text.new {
        text = ctx.clock_str(),
        font = "DejaVu Sans 16",
        r = theme.fg_rgb[1], g = theme.fg_rgb[2], b = theme.fg_rgb[3],
        align = "center", valign = "center",
    }
    local top_date = W.Text.new {
        text = ctx.date_str(),
        font = "DejaVu Sans 11",
        r = theme.fg_rgb[1], g = theme.fg_rgb[2], b = theme.fg_rgb[3],
        align = "center", valign = "center",
    }
    local top_bar = W.Group.new {
        orientation = "vertical",
        spacing = 0,
        padding = 0,
        children = {
            { widget = spacer(12), weight = 0 },
            { widget = W.Group.new {
                orientation = "horizontal",
                spacing = 10,
                padding = 0,
                children = {
                    { widget = W.Text.new { text = "" }, weight = 1 },
                    { widget = top_clock, weight = 0 },
                    { widget = top_date,  weight = 0 },
                    { widget = W.Text.new { text = "" }, weight = 1 },
                },
            }, weight = 0 },
            { widget = spacer(10), weight = 0 },
        },
    }

    local input_row = W.Group.new {
        orientation = "horizontal",
        spacing = 6,
        padding = 0,
        children = {
            { widget = W.Text.new { text = "" }, weight = 1 },
            { widget = pass_input, weight = 0 },
            { widget = go_btn,     weight = 0 },
            { widget = W.Text.new { text = "" }, weight = 1 },
        },
    }

    local card_content = W.Group.new {
        orientation = "vertical",
        spacing = 0,
        padding = 28,
        children = {
            { widget = centered(avatar),      weight = 0 },
            { widget = spacer(16),            weight = 0 },
            { widget = centered(name_lbl),    weight = 0 },
            { widget = spacer(22),            weight = 0 },
            { widget = input_row,             weight = 0 },
            { widget = spacer(8),             weight = 0 },
            { widget = centered(error_lbl),   weight = 0 },
            { widget = spacer(16),            weight = 0 },
            { widget = centered(pills_container), weight = 0 },
            { widget = spacer(18),            weight = 0 },
            { widget = centered(power_row),   weight = 0 },
        },
    }

    local card = Card.new {
        content = card_content,
        bg_rgb  = theme.bg_card_rgb,
        alpha   = 0.92,
        radius  = 8,
    }

    -- Card centrada algo por debajo del centro (mas aire arriba,
    -- como el unlock dialog de GNOME).
    local middle = W.Group.new {
        orientation = "vertical",
        padding = 0,
        children = {
            { widget = W.Text.new { text = "" }, weight = 3 },
            { widget = W.Group.new {
                orientation = "horizontal",
                padding = 0,
                children = {
                    { widget = W.Text.new { text = "" }, weight = 0,
                      min_width = 60, max_width = 60 },
                    { widget = card, weight = 1 },
                    { widget = W.Text.new { text = "" }, weight = 0,
                      min_width = 60, max_width = 60 },
                },
            }, weight = 0 },
            { widget = W.Text.new { text = "" }, weight = 2 },
        },
    }

    return W.Group.new {
        orientation = "vertical",
        spacing = 0,
        padding = 0,
        children = {
            { widget = top_bar, weight = 0 },
            { widget = middle,  weight = 1 },
        },
    }
end

return M
