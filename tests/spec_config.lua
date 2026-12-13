-- spec_config.lua: specs de lefty_config (puro).
-- Uso: ./run tests/spec_config.lua
local lcfg = require("lefty_config")
local theme = require("lib.theme")

local passed, failed = 0, 0
local function spec(name, fn)
    local ok, err = pcall(fn)
    if ok then passed = passed + 1
    else failed = failed + 1; io.stderr:write("FALLA: " .. name .. ": " .. tostring(err) .. "\n") end
end
local function eq(a, b, ctx)
    if a ~= b then error(("esperado %s, obtenido %s (%s)"):format(tostring(b), tostring(a), ctx or "")) end
end

spec("palette resuelta contra el catálogo de LaneTK", function()
    local conf = { layout = "gnome", palette = "dracula" }
    eq(lcfg.palette_path(conf, theme), theme.PALETTE_DIR .. "/dracula.lua")
end)

spec("palette vacía o ausente => nil (default del toolkit)", function()
    eq(lcfg.palette_path({}, theme), nil)
    eq(lcfg.palette_path({ palette = "" }, theme), nil)
end)

spec("palette inexistente => nil (para avisar)", function()
    local p = lcfg.palette_path({ palette = "no-existe-xyz" }, theme)
    eq(p, nil)
end)

spec("load sin archivo devuelve tabla vacía", function()
    eq(type(lcfg.load()), "table")
end)

print(("spec_config: %d ok, %d fallan"):format(passed, failed))
if failed > 0 then os.exit(1) end
