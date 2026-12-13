-- Layout "win8": pantalla de bloqueo estilo Windows 8.
--
-- Reloj gigante arriba-izquierda (tipografía Thin), fecha debajo;
-- centro: avatar, nombre, input y error; abajo: pills de sesion y
-- power. Todo sobre fondo limpio, sin card (como win10).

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
    local FloatingBlock   = ctx.FloatingBlock
    local Overlay         = ctx.Overlay

    -- Reloj gigante estilo win8.
    local clock_lbl = W.Text.new {
        text = ctx.clock_str(),
        font = "DejaVu Sans Thin 96",
        r = 0.98, g = 0.98, b = 0.98,
        align = "left", valign = "center",
    }
    local date_lbl = W.Text.new {
        text = ctx.date_str(),
        font = "DejaVu Sans 16",
        r = theme.fg_rgb[1], g = theme.fg_rgb[2], b = theme.fg_rgb[3],
        align = "left", valign = "center",
    }

    local clock_block = FloatingBlock.new {
        content = W.Group.new {
            orientation = "vertical",
            spacing = 0,
            padding = 0,
            children = {
                { widget = spacer(40), weight = 0 },
                { widget = clock_lbl,  weight = 0 },
                { widget = spacer(4),  weight = 0 },
                { widget = date_lbl,   weight = 0 },
            },
        },
        block_width = 700,
        block_height = 240,
    }

    local center_col = W.Group.new {
        orientation = "vertical",
        spacing = 0,
        padding = 0,
        children = {
            { widget = W.Text.new { text = "" }, weight = 2 },
            { widget = centered(avatar),         weight = 0 },
            { widget = spacer(14),               weight = 0 },
            { widget = centered(name_lbl),       weight = 0 },
            { widget = spacer(18),               weight = 0 },
            { widget = W.Group.new {
                orientation = "horizontal",
                spacing = 6,
                padding = 0,
                children = {
                    { widget = W.Text.new { text = "" }, weight = 1 },
                    { widget = pass_input, weight = 0 },
                    { widget = go_btn,     weight = 0 },
                    { widget = W.Text.new { text = "" }, weight = 1 },
                },
            }, weight = 0 },
            { widget = spacer(8),                weight = 0 },
            { widget = centered(error_lbl),      weight = 0 },
            { widget = W.Text.new { text = "" }, weight = 3 },
        },
    }

    local bottom_row = W.Group.new {
        orientation = "vertical",
        spacing = 0,
        padding = 0,
        children = {
            { widget = centered(pills_container), weight = 0 },
            { widget = spacer(14),                weight = 0 },
            { widget = centered(power_row),       weight = 0 },
            { widget = spacer(28),                weight = 0 },
        },
    }

    local ov = Overlay.new {}
    ov:add(W.Group.new {
        orientation = "vertical",
        padding = 0,
        children = {
            { widget = center_col,  weight = 1 },
            { widget = bottom_row,  weight = 0 },
        },
    })
    ov:add(clock_block)
    return ov
end

return M
