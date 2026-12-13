---@type AtlasScript
local Playground = {}
local meshes = {}
local pitch, yaw, speed, looking = -9, 0, 3, false
local flipped, culling, custom = false, true, true
local triangle = {position = {-3.35, 2.18, -1.4}, rotation = {0, 0, 15}}
local panel = {position = {3.15, 2.18, -1.4}, rotation = {0, 0, 0}}
local prism = {position = {1.9, 0.84, 0}, rotation = {12, -30, 0}}
local gradient = {shader = "shaders/example.atlas", color = {0.9, 0.12, 0.16}}
local brick = "TextTexture.jpg"

local player = {
    shape = "capsule", start = {0, -0.45, 0}, finish = {0, 0.45, 0}, radius = 0.28,
    position = {0, 0.73, 7}
}
local floor = {
    shape = "aabb", mass = 0, restitution = 0.65,
    position = {0, -0.15, 0}, scale = {14, 0.3, 16}
}
local wall = {shape = "aabb", mass = 0, position = {0, 0.85, -0.65}, scale = {1.1, 1.7, 0.6}}
local cube = {shape = "aabb", scale = {0.85, 0.85, 0.85}, restitution = 0.65}

---@type AtlasLight[]
local lights = {
    {type = "directional", rotation = {-36, 22, 0}, intensity = 0.85},
    {type = "point", position = {2.15, 1.55, 1.1}, color = {0.32, 0.62, 1}, intensity = 1.8, range = 4,
     shadowStrength = 0.8},
    {type = "spot", position = {-1.85, 2.5, 2.4}, rotation = {-35, 0, 0},
     color = {1, 0.65, 0.35}, intensity = 2, range = 5, inner = 14, outer = 26, shadowFilterRadius = 2}
}
local lightIds = {}

local function resetCube()
    cube.position = {-1.85, 2.4, 0.3}
    cube.velocity = {0, 0, 0}
end

function Playground.Start()
    Renderer.background({0.075, 0.115, 0.17})
    Renderer.culling(culling)
    Renderer.ambient({0.45, 0.45, 0.45})
    Renderer.setShadowBounds({minimum = {-7, -0.3, -8}, maximum = {7, 3.5, 8}})
    for i, light in ipairs(lights) do
        lightIds[i] = Renderer.addLight(light)
    end
    meshes.floor = Renderer.create("cube", {
        texture = brick, wrap = "repeat", repeatU = 7, repeatV = 8, color = {0.42, 0.49, 0.54},
        castShadows = false
    })
    meshes.wall = Renderer.create("cube")
    meshes.cube = Renderer.create("cube", {texture = brick})
    meshes.triangle = Renderer.create("triangle", gradient)
    meshes.panel = Renderer.create("rectangle", {texture = brick, width = 1.2, height = 1.2})
    meshes.prism = Renderer.create("prism", {
        radius = 0.63, depth = 0.8, sides = 5, color = {0.32, 0.29, 0.85}, shininess = 20,
        castShadows = false
    })
    Renderer.setTransform(meshes.floor, floor)
    Renderer.setTransform(meshes.wall, wall)
    for _, mesh in ipairs({meshes.floor, meshes.cube, meshes.prism, meshes.wall}) do
        Renderer.RegisterRenderable(mesh)
    end
    resetCube()
end

-- Only the moving body needs its response against a static obstacle.
local function resolve(body, obstacle)
    local hit = Physics.testCollision(body, obstacle)
    if not hit then return false end
    for i = 1, 3 do
        body.position[i] = body.position[i] + hit.first.positionCorrection[i]
        body.velocity[i] = body.velocity[i] + hit.first.velocityChange[i]
    end
    return true
end

local function held(key)
    return Input.GetPressed(key) and 1 or 0
end

local function fly(dt)
    local right = Input.GetPressed("MouseRight")
    if right ~= looking then
        looking = right
        Input.capture(right)
    elseif looking then
        local x, y = Input.GetMouseDelta()
        yaw = yaw - x * 0.15
        pitch = math.max(-89, math.min(89, pitch - y * 0.15))
    end
    speed = math.max(0.25, math.min(30, speed * 1.25 ^ Input.GetMouseScroll()))
    local rotation = {pitch, yaw, 0}
    local x, z = held("D") - held("A"), held("S") - held("W")
    local length = math.sqrt(x*x + z*z)
    local rate = speed / math.max(1, length)
    player.velocity = Renderer.rotate({x * rate, 0, z * rate}, rotation)

    -- Keep each step shorter than the capsule radius.
    local steps = math.max(1, math.ceil(length * rate * dt / 0.12))
    local touched = false
    for step = 1, steps do
        for i = 1, 3 do
            player.position[i] = player.position[i] + player.velocity[i] * dt / steps
        end
        resolve(player, floor)
        if resolve(player, wall) then touched = true end
    end
    local p = player.position
    Renderer.camera({position = {p[1], p[2] + 0.65, p[3]}, rotation = rotation})
    return touched
end

local function drop(dt)
    if Input.GetDown("Space") then resetCube() end
    local steps = math.max(1, math.ceil(dt * 120))
    local step = dt / steps
    for i = 1, steps do
        cube.velocity[2] = cube.velocity[2] - 9.81 * step
        cube.position[2] = cube.position[2] + cube.velocity[2] * step
        resolve(cube, floor)
    end
end

---@param dt number Elapsed seconds since the last frame.
function Playground.Update(dt)
    if Input.GetDown("Escape") then
        Input.close()
        return
    end
    local touched = fly(math.min(dt, 0.1))
    drop(math.min(dt, 0.1))
    for i, light in ipairs(lights) do
        if Input.GetDown("Digit" .. i) then
            if lightIds[i] then
                Renderer.removeLight(lightIds[i])
                lightIds[i] = nil
            else
                lightIds[i] = Renderer.addLight(light)
            end
        end
    end
    if Input.GetDown("C") then
        culling = not culling
        Renderer.culling(culling)
    end
    if Input.GetDown("F") then
        flipped = not flipped
        triangle.rotation[2] = flipped and 180 or 0
        panel.rotation[2] = triangle.rotation[2]
    end
    if Input.GetDown("M") then
        custom = not custom
        Renderer.material(meshes.triangle, custom and gradient or {})
    end
    triangle.position[1] = triangle.position[1] + (held("Right") - held("Left")) * dt
    prism.rotation[2] = prism.rotation[2] + 25 * dt

    Renderer.setTransform(meshes.cube, cube)
    Renderer.setColor(meshes.wall, touched and {1, 0.53, 0.13} or {0.13, 0.50, 0.43})
    Renderer.draw(meshes.triangle, triangle)
    Renderer.draw(meshes.panel, panel)
    Renderer.setTransform(meshes.prism, prism)
end

return Playground
