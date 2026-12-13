# AtlasEngine Lua API

LuaDevelopment includes the Lua 5.4 launcher, the packager and VS Code support. The launcher binds the same native library as the C++ playground. Edit [project/Main.lua](project/Main.lua) and [the example scene](project/assets/scripts/Playground.lua) to get started.

## Start a workspace

1. Extract the whole kit to a writable directory on Windows x64. Running the scene requires an OpenGL 3.3 core driver. Packaging also requires Python 3.10+ on PATH.
2. With VS Code installed, run [setup.bat](setup.bat). It checks for the LuaLS extension (`sumneko.lua`), installs it from Marketplace if missing and opens the kit folder. First-time installation needs internet access. `setup.bat --no-open` performs the same checks without opening a window.
3. Keep the **kit root** open in VS Code so the workspace tasks, module paths and [AtlasLib.lua](Definitions/AtlasLib.lua) definitions are active. In a Lua file, type `Renderer.` or press Ctrl+Space inside `Input.GetDown("")`. Hover over a call for its signature and help.
4. Open the command palette and choose **Tasks → Run Task**. Pick **Atlas: Run Lua scene** to play directly from source. Press Escape to exit.

**Ctrl+Shift+B** runs **Atlas: Rebuild release and ZIP**. It replaces the generated `Builds/project/` and `Builds/project.zip` after validation. **Atlas: Rebuild debug** writes source files to `Builds/Debug/project/`. Close the previous game before rebuilding. Keep saves outside these folders.

```text
LuaDevelopment/
    setup.bat
    .vscode/
    .luarc.json
    Definitions/AtlasLib.lua
    api.md
    packager.py
    Runtime/
    project/
        Main.lua
        assets/
```

Settings are local to the workspace. Keep definitions outside `project/` and never import them in game code. The launcher provides the functions at runtime.

For a different game folder, replace `project` in [.luarc.json](.luarc.json) and [.vscode/tasks.json](.vscode/tasks.json) with its name. You can also run these commands directly from the kit root.

~~~powershell
.\Runtime\Launcher.exe project
python packager.py project --zip
.\Builds\project\project.exe
~~~

Release builds compile Lua to stripped bytecode. Add `--debug` to preserve Lua source, `--name "My Game"` to rename the executable or `--overwrite` to replace an existing build. Ship the whole output folder or its ZIP. The game runs without Python or VS Code.

The supplied launcher and native example share the same renderer, physics and input implementation. The Lua scene shows a fly camera, lighting, culling, a textured bouncing cube and capsule collision. [Lua entry point](project/Main.lua) · [Lua scene](project/assets/scripts/Playground.lua)

| Task | Lua scene | Native C++ scene |
| --- | --- | --- |
| Frame lifecycle | Start() initializes the scene and Update(dt) draws after the launcher clears. | Create a Window, poll EventBus, call beginFrame(), draw, then present(). |
| Mesh ownership | Renderer.create("cube") returns an ID. Use Renderer.draw(id) and optionally Renderer.destroy(id). | Renderer::cube() returns an owning C++ object. Call mesh.draw() while the window and graphics context are alive. |
| Transforms | Use tables with position, Euler rotation in degrees and scale. | Edit a Transform and convert Euler angles with Math::fromEulerDegrees(). |
| Materials and assets | Set texture and shader paths on Renderer.create or Renderer.material. | Use Texture::load2D and ShaderCompiler::registerShader, then assign them to mesh.material. |
| Input | Input.GetPressed("W") reads the launcher window. | Input::GetPressed(KeyCode::W, window.id()) can select a window. |
| Physics | Physics.testCollision(a, b) queries body tables. | PhysicsObject::testCollision(other) queries typed objects. Apply the returned corrections in either language. |

Controls include right mouse drag to look, WASD to move, the wheel to adjust speed, Space to reset the cube, 1 through 3 to toggle lights, F to flip the panels, C for culling, M to switch materials, arrow keys to move the triangle, and Escape to close.

## Lua API

Lua uses the launcher's window and frame loop. Use the [C++ kit](../CDevelopment/api.md) for manual event polling and buffer swaps, standalone native resources, or draw calls that take explicit view-projection matrices and a caller-owned light collection. The Lua setters below work with launcher-owned meshes and lights.

### Lua First scene

Keep `Main.lua` in the project root. It returns a configuration with an ordered `scripts` array. Each script is a table. A module can return the same table as the inline example below.

```lua
local scene = {}
local cube
local angle = 0

function scene.Start()
    Renderer.background({0.075, 0.115, 0.17})
    cube = Renderer.create("cube", {texture = "TextTexture.jpg"})
end

function scene.Update(dt)
    if Input.GetDown("Escape") then
        Input.close()
        return
    end
    angle = angle + 30 * dt
    Renderer.camera({position = {0, 0, 4}})
    Renderer.draw(cube, {rotation = {15, angle, 0}})
end

return {
    window = {title = "First scene", width = 960, height = 640, vsync = true},
    scripts = {scene}
}
```

One Lua state runs every `Start()` before the first frame. Create GPU resources in `Start` or later, after the launcher creates the window. Each frame the launcher polls input, clears the window, calls `Update(dt)` in script order and presents once. Time is in seconds. Minimized windows still update and skip drawing. Native errors become Lua errors. Use `pcall` to handle an expected failure.

### Lua windows and events

`Main.lua` accepts an optional `window.flags` integer. Combine `WindowFlags.Resizable`, `Borderless`, `Hidden`, `Fullscreen` and `AlwaysOnTop` with bitwise OR. `WindowFlags.None` clears all flags. The default is resizable. `Window.editFlags(mask)` replaces all flags, so read `Window.flags()` first to preserve the existing bits. Hidden windows keep updating.

```lua
-- In Start, keep the returned ID in a module-local variable.
preview = Window.create({title = "Preview", width = 640, height = 480,
                         flags = WindowFlags.Resizable | WindowFlags.Borderless})

-- In Update, after drawing the main view.
if Window.isOpen(preview) then
    Window.select(preview)
    Renderer.camera({position = {0, 0, 5}, halfExtent = 2})
    Renderer.draw(cube)
    Window.select(Window.main())
end
```

The primary window is selected at the start of each frame. `Window.create` keeps the current selection. `Window.select` switches the input and draw target. The launcher clears each target on its first use and presents each drawable target once. Camera and graphics settings are shared, so set the camera for each view. `Window.id()` and `Window.pixelSize()` return the selected ID and framebuffer dimensions respectively. `Window.setVSync(enabled)` returns false if the driver declines. `Window.close()` closes the selected window. Closing the main window ends the game.

The launcher polls once. `EventBus.RetrieveResults("KeyDown")` returns an ordered array of event copies. `EventBus.RetrieveLatest("KeyDown")` returns one event or `nil`. Omit the type for all events. `EventBus.HasEvents(type)` checks the current frame. Use `event.windowId` to filter windows, `event.key` and `event.isRepeat` for keys, and `Window.setTextInput(true)` with `TextInput` events for UTF-8 text.

### Lua time and math

`Engine.GetDeltaTime()` returns the same seconds as `Update(dt)`, initially zero. `Engine.GetDeltaTimeF()` rounds to float. Vectors are two- or three-number arrays. `Math.add`, `multiply`, `dot`, `length` and `normalize` work with either dimension. `Math.cross` takes 3D vectors. `Math.radians`, `degrees`, `sin`, `cos` and `sqrt` use engine float math.

`Math.rotate({1, 0}, 90)` rotates an XY vector by degrees. For 3D, use `local q = Math.fromEulerDegrees({0, 90, 0})` and `Math.rotate({0, 0, -1}, q)`. Quaternions use W, X, Y, Z order. `Math.compose(left, right)` applies the right rotation first. `Math.toEulerDegrees(q)` returns equivalent angles. A transform accepts either `rotation` in Euler degrees or `quaternion`, never both.

### Lua Files

Choose any subdirectories within `assets/`. Asset paths include the extension and omit the `assets/` prefix. Use forward slashes or Lua long strings for literal backslashes.

| File relative to the project | Lua usage |
| --- | --- |
| `assets/textures/tex.png` | `Renderer.create("cube", {texture = [[textures\tex.png]]})` |
| `assets/effects/warm.atlas` | `Renderer.material(id, {shader = "effects/warm.atlas"})` |
| `assets/levels/Forest.lua` | `require("levels.Forest")` |
| `assets/levels/Forest/init.lua` | `require("levels.Forest")` when there is no matching file |
| `assets/config/map.txt` | `io.open("assets/config/map.txt", "r")` |

The shader and texture loaders reject absolute paths and escapes. Lua imports search assets first, then the project directory for compatibility. The packager compiles modules recursively and preserves relative paths. Standard Lua file I/O uses the game directory. Run trusted code only.

### Lua Renderer

Use three-number arrays for positions, scales, Euler angles in degrees and RGB colors. A transform table accepts `position`, `rotation` and `scale`. Defaults are zero translation, zero rotation and unit scale. The camera faces local −Z with +Y up.

| Call | Behavior |
| --- | --- |
| `Renderer.create(kind, options)` | Returns an integer mesh ID. Options are optional and may include transform fields, material fields and dimensions. |
| `Renderer.draw(id, transform, color)` | Draw once this frame. Omit either optional argument or pass `nil` to keep its last value. A supplied transform replaces all three transform fields. |
| `Renderer.material(id, options)` | Replace the material. An empty table restores built-in defaults. Loading a texture here uploads it again, so switch on changes only. |
| `Renderer.setColor(id, rgb)` | Set the base color without drawing or changing other material fields. RGB components must be finite and nonnegative. |
| `Renderer.updateMaterial(id, changes)` | Apply only the supplied material fields. Omitted textures and shader stay attached. |
| `Renderer.updateTransform(id, changes)` | Apply only the supplied position, rotation or scale. `setTransform` replaces the entire transform. |
| `Renderer.setSampling(id, slot, changes)` | Edit sampling for `"texture"` or `"cubemap"` without reloading the image. |
| `Renderer.setLighting(id, changes)` | Edit the mesh's fallback directional lighting using `direction`, `color` or `ambient`. Direction is the world-space direction in which light travels. |
| `Renderer.destroy(id)` | Release a mesh early. Returns false for a missing ID. The scene owns remaining meshes until shutdown. |
| `Renderer.camera(transform)` | Set the active camera. Perspective `fov` defaults to 45 vertical degrees. Set `halfExtent` for orthographic projection. `near` and `far` default to 0.1 and 100. Reapply after resizes. |
| `Renderer.rotate(vector, angles)` | Return a new vector rotated by Euler degrees using engine math. |
| `Renderer.background(rgb)` | Set the next clear color. |
| `Renderer.culling(enabled)` | Toggle backface culling, including one-sided panels. |

`"triangle"` and `"cube"` accept `side` (1). `"rectangle"` accepts `width` and `height` (1 each). `"prism"` accepts `radius` (0.5), `depth` (1) and `sides` (3 to 4096, default 3). Triangles and rectangles default to unlit materials. Cubes and prisms use lighting. Set `repeatU` and `repeatV` at creation for UV scale.

#### Draw buffer

Changes made with the setters apply to both immediate draws and registered meshes. For example, after registration you can tint and move a mesh without issuing an extra draw.

```lua
Renderer.setColor(mesh, {1, 0.45, 0.2})
Renderer.updateMaterial(mesh, {opacity = 0.8})
Renderer.updateTransform(mesh, {position = {0.25, 0, 0}})
```

Use `Renderer.RegisterRenderable(id)` once in `Start` or `Update`. The launcher draws the mesh just before each drawable window it presents. Buffered meshes follow registration order and draw after any immediate draws. Setting the scene ambient light or adding a light enables scene lighting for buffered 3D meshes.

```lua
local mesh = Renderer.create("rectangle")
Renderer.RegisterRenderable(mesh)

-- In Update, change the transform without issuing a second draw.
Renderer.setTransform(mesh, {position = {0.25, 0, 0}})

-- When done, remove a registration or clear the entire buffer.
Renderer.RemoveRenderable(mesh)
Renderer.PurgeDrawBuffer()
```

Duplicate registration returns `false`, and removal returns whether the live mesh was registered. Purging leaves mesh IDs usable. Destroying a mesh also unregisters it. Use immediate `Renderer.draw` for per-window control.

#### Custom geometry and textures

Use one-based triangle indices in Lua. Each optional `normals` and `texCoords` array must match the vertex count. The engine generates missing attributes. `renderType` defaults to `"3D"`.

```lua
local panel = Renderer.create("mesh", {
    renderType = "2D",
    points = {{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}},
    indices = {1, 2, 3},
    texCoords = {{0, 0}, {1, 0}, {0.5, 1}},
    texture = "TextTexture.jpg", minFilter = "linear", magFilter = "nearest"
})
Renderer.uvRegion(panel, {0, 0}, {0.5, 1})  -- Left half of the image.
```

Material fields include `color`, `ambient`, `diffuse`, `specular`, `shininess`, `opacity`, `texture` (2D), `cubemap` and `shader`. A cubemap table supplies six equally sized square image paths named `positiveX`, `negativeX`, `positiveY`, `negativeY`, `positiveZ` and `negativeZ`. `Renderer.textureSize(id, "cubemap")` returns width, height and mip count or `nil` for an empty slot. Omit the slot for the 2D texture.

`wrap` sets all axes to `"clamp"`, `"repeat"` or `"mirror"`. Override individual axes with `wrapU`, `wrapV` or `wrapW`. `minFilter` and `magFilter` accept `"linear"` or `"nearest"`. `mipmap` also accepts `"disabled"`. Sampling passed to `material` or `updateMaterial` applies to both slots. Use `setSampling` to configure them independently. In `updateMaterial`, pass `texture = ""` or `cubemap = false` to clear that image slot, or `shader = ""` to use the built-in shader. UV regions use a normalized bottom-left offset and scale, independent of the material. The kit includes an [example shader](project/assets/shaders/example.atlas).

`Core.graphicsSettings()` returns a snapshot. `Core.setGraphicsSettings({rasterMode = "wireframe"})` changes only the specified fields. Other options include `"fill"`, `frontFace` (`"ccw"` or `"cw"`), `depthComparison` (`"less"` or `"lessEqual"`), and the booleans `depthTest`, `depthWrite` and `backfaceCulling`. These affect every window. Disabling depth or reversing face winding can hide objects or make draw order visible. `Core.resetGraphicsSettings()` restores defaults.

#### Lights

`Renderer.editLight(id, {intensity = 0.5})` changes only the intensity. Omitted fields keep their current values. `Renderer.updateLight` still replaces the full light and requires its type. Buffered and immediate 3D draws use scene lighting once it has been enabled through `addLight` or `ambient`.

`Renderer.ambient(rgb)` sets the global ambient color. `Renderer.addLight(options)` returns a light ID. Use `Renderer.removeLight(id)` to remove it and get a boolean success value. The scene holds up to 16 lights. Calling either ambient or addLight enables scene lighting. Removing the last light leaves ambient lighting active.

```lua
local sun = Renderer.addLight({
    type = "directional", rotation = {-36, 22, 0}, intensity = 0.85
})
```

Light types are `"directional"`, `"point"` and `"spot"`. All take `color` and `intensity`. Directional and spot lights aim down rotated local −Z. Point and spot lights use `position` and positive `range`. Spot half angles in degrees satisfy `0 <= inner < outer <= 90`. `Renderer.updateLight(id, options)` replaces a light and retains its ID. Supply the full description including its type.

#### Scene shadows

The DrawBuffer prepares shadows for all participating directional, point and spot lights, up to the scene limit of 16 lights. A shadow dims only that light's direct diffuse and specular contribution. Ambient illumination and other lights remain independent.

| Setting | Default | Effect |
| --- | --- | --- |
| Light `castShadows` | `true` | Allow geometry to block this light. |
| Light `receiveShadows` | `true` | Apply occlusion to the light's contribution on receiving surfaces. |
| Material `castShadows` | `true` | Include this opaque 3D mesh in the caster set. |
| Material `receiveShadows` | `true` | Shade this 3D surface using participating lights' shadows. |
| Light `shadowStrength` | `1` | Fraction of direct light removed in full shadow, from 0 to 1. |
| Light `shadowBias` | `0.00005` | Normalized depth offset from 0 to 1. Increase slightly to reduce self-shadow speckles. Excess bias separates shadows from objects. |
| Light `shadowFilterRadius` | `1` | Use 0 for a hard edge, 1 for 3×3 filtering or 2 for 5×5 filtering. |

Both light flags must be enabled. A caster needs its material's `castShadows`, and a receiver needs its material's `receiveShadows`. These can be different objects. A mesh needs both flags to shadow itself. Transparent meshes and 2D shapes never cast. A light with either flag disabled or zero shadow strength still illuminates the scene.

Set material flags with `Renderer.create`, `Renderer.material` or `Renderer.updateMaterial`. Set light options when creating the light or change selected fields with `Renderer.editLight`.

```lua
Renderer.addLight({type = "directional", rotation = {-36, 22, 0}})
local lamp = Renderer.addLight({type = "point", position = {2, 3, 1}})
Renderer.editLight(lamp, {shadowStrength = 0.8, shadowFilterRadius = 2})
Renderer.setShadowBounds({minimum = {-7, -0.3, -8}, maximum = {7, 3.5, 8}, resolution = 1024})
Renderer.updateMaterial(floorMesh, {castShadows = false})
Renderer.RegisterRenderable(floorMesh)
Renderer.RegisterRenderable(cubeMesh)
```

Directional bounds default to `{-10, -5, -10}` through `{10, 10, 10}` in world units. Local lights use their own position and range, with a near plane at 0.1% of range. A spotlight also uses its rotation and outer half angle. Resolution defaults to 1024 × 1024 per view. Point lights and spotlights with an outer half angle of at least 85° use six views each. Other lights use one. Lower resolution or disable shadows on fill lights to reduce GPU memory use.

Each scene caches its depth layers across frames and windows. Moving a light refreshes its affected views. Moving a caster, changing the caster set, resizing the maps or changing the layer count can refresh all views. Moving only the camera or a receiver, changing light color, adjusting a positive strength, or editing bias or filtering reuses cached depth.

`Renderer.setShadowBounds` preserves omitted fields. Its resolution applies to every light. For immediate draws, call `Renderer.prepareShadows` in `Update` after editing transforms. It applies to subsequent immediate draws in that update. Supply the caster mesh IDs, including any receivers that should also cast.

```lua
Renderer.prepareShadows({cubeMesh})
Renderer.draw(floorMesh)
Renderer.draw(cubeMesh)
```

The existing `Renderer.prepareDirectionalShadow(sunId, options, casters)` selects one directional light for immediate draws. Pass `minimum`, `maximum` and optional `resolution` in the options table. DrawBuffer registrations and immediate caster lists are independent.

### Lua Input

Use the case-sensitive [KeyCode names](Definitions/AtlasLib.lua) as strings, including `"W"`, `"Digit1"`, `"Space"`, `"Left"` and `"MouseRight"`.

- `Input.GetDown(key)` and `Input.GetUp(key)` report press and release edges this frame. `Input.GetPressed(key)` reports held state.
- `local dx, dy = Input.GetMouseDelta()` reads relative motion. `Input.GetMouseScroll()` returns −1, 0 or 1.
- `Input.capture(true)` hides the cursor and enables relative mouse motion. Pass `false` to release it.
- `Input.close()` closes the selected window. Return from the callback after closing the main window.

### Lua Physics

Bodies are plain tables. Both queries use current values and leave the tables unchanged. Set `shape` and any transform fields, plus `velocity` in units per second, `mass` (default 1, zero is static) and `restitution` (0 to 1, default 0).

| Shape | Local geometry |
| --- | --- |
| `"sphere"` | `center` and `radius` (0.5) |
| `"aabb"` | `min` and `max` default to opposite corners of the centered unit cube. Stays axis aligned. |
| `"obb"` | `center` and `halfExtents` (0.5 per axis). Use `rotation` for orientation. |
| `"capsule"` | `start` and `finish` are hemisphere centers. `radius` defaults to 0.5. |

`Physics.overlaps(a, b)` returns a boolean. `Physics.contact(a, b)` returns `nil` for separation or just the separation `normal` for the first body and `penetrationDepth`. `Physics.testCollision(a, b)` also computes `first` and `second` responses in argument order. It returns `nil` for separated bodies or a self query. Apply each body's correction and velocity change once if you want resolution.

```lua
local ball = {shape = "sphere", position = {0, 0.9, 0}, velocity = {0, -1, 0}}
local floor = {shape = "aabb", mass = 0}
local hit = Physics.testCollision(ball, floor)
if hit then
    for i = 1, 3 do
        ball.position[i] = ball.position[i] + hit.first.positionCorrection[i]
        ball.velocity[i] = ball.velocity[i] + hit.first.velocityChange[i]
    end
end
```

The game controls integration, gravity and substeps. Pass a body's table directly as the transform to `Renderer.draw` to display its current pose.
