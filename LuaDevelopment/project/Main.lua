---@type AtlasApplication
local game = {
    window = {
        title = "AtlasEngine Lua Playground | WASD: move | Space: drop cube | 1/2/3: lights",
        width = 960, height = 640, vsync = true
    },
    scripts = { (require("scripts.Playground")) }
}

return game
