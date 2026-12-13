-- lefty_config.lua: carga de la configuración del greeter.
--
-- Busca el archivo de configuración de lefty. Orden:
--   1. $LEFTY_CONFIG (env var, override manual)
--   2. /etc/greetd/lefty.conf (instalación de sistema)
--   3. $HOME/.config/lefty/config.conf (usuario, para desarrollo)
-- Devuelve una tabla con las claves parseadas (key=value simples).
--
-- Claves: layout, users_blacklist, palette (nombre en palettes/ de
-- LaneTK; vacío = la paleta por defecto del toolkit).

local M = {}

function M.load()
    local paths = {
        os.getenv("LEFTY_CONFIG"),
        "/etc/greetd/lefty.conf",
        (os.getenv("HOME") or "") .. "/.config/lefty/config.conf",
    }
    for _, p in ipairs(paths) do
        if p and p ~= "" then
            local f = io.open(p, "r")
            if f then
                local conf = { _path = p }
                for line in f:lines() do
                    local k, v = line:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
                    if k and v and v ~= "" and v:sub(1, 1) ~= "#" then
                        conf[k] = v
                    end
                end
                f:close()
                -- Sin palette propia, hereda theme.palette de la
                -- config compartida del escritorio (~/.config/lane/
                -- config.lua, B6: UNA config para todo el entorno).
                -- "palette =" vacío sigue siendo "default" explícito.
                if conf.palette == nil then
                    local ok, lc = pcall(require, "lib.config")
                    if ok and lc and lc.get then
                        local ok2, name = pcall(function()
                            return lc.get().theme and lc.get().theme.palette
                        end)
                        if ok2 and type(name) == "string" and name ~= "" then
                            conf.palette = name
                        end
                    end
                end
                return conf
            end
        end
    end
    return {}
end

-- Resuelve la paleta pedida en config contra el catálogo de LaneTK.
-- Devuelve ruta absoluta o nil (=> que theme.load aplique su orden
-- habitual). No lanza: un nombre erróneo solo avisa.
function M.palette_path(cfg, theme)
    local name = cfg and cfg.palette
    if not name or name == "" then return nil end
    local dir = theme and theme.PALETTE_DIR
    if not dir then return nil end
    local path = dir .. "/" .. name .. ".lua"
    local f = io.open(path, "r")
    if not f then return nil, name end
    f:close()
    return path
end

return M
