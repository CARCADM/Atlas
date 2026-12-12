# AtlasEngine development API

Lua is the primary language for developing scenes with the Atlas renderer. Author your scene in the workspace folder that contains `Main.lua`. Use the C++17 SDK when you need native integration, arbitrary mesh data, cubemaps or lower-level window and graphics controls.

## Start a workspace

Extract the whole kit on Windows x64 with Python 3.10 or later and an OpenGL 3.3 core driver. Rename the supplied `project/` folder to your game name, then open only that folder in your editor. Author your game in `Main.lua` and `assets/`.

```text
Development/
    api.md
    packager.py
    Runtime/
    SDK/
    My Game/
        Main.lua
        assets/
        main.cpp
        CMakeLists.txt
```

The runtime and packager sit alongside your workspace. `main.cpp` and `CMakeLists.txt` support the optional native workflow. Run these commands from the extracted `Development/` directory.

~~~powershell
.\Runtime\Launcher.exe "My Game"
python packager.py "My Game"
& ".\Builds\My Game\My Game.exe"
~~~

If you kept the original folder name, use project in place of My Game. Release builds compile Lua to stripped bytecode. Add --debug to package the Lua source, --zip to create an archive, or --overwrite to replace an existing build. Ship the whole output folder or its ZIP. The release executable and DLLs run without Python.

The supplied launcher and native example share the same renderer, physics and input implementation. The Lua scene shows a fly camera, lighting, culling, a textured bouncing cube and capsule collision. [Lua entry point](project/Main.lua) · [Lua scene](project/assets/scripts/Playground.lua) · [C++ scene](project/main.cpp)

| Task | Lua scene | Native C++ scene |
| --- | --- | --- |
| Frame lifecycle | Start() initializes the scene and Update(dt) draws after the launcher clears. | Create a Window, poll EventBus, call beginFrame(), draw, then present(). |
| Mesh ownership | Renderer.create("cube") returns an ID. Use Renderer.draw(id) and optionally Renderer.destroy(id). | Renderer::cube() returns an owning C++ object. Call mesh.draw() while the window and graphics context are alive. |
| Transforms | Use tables with position, Euler rotation in degrees and scale. | Edit a Transform and convert Euler angles with Math::fromEulerDegrees(). |
| Materials and assets | Set texture and shader paths on Renderer.create or Renderer.material. | Use Texture::load2D and ShaderCompiler::registerShader, then assign them to mesh.material. |
| Input | Input.GetPressed("W") reads the launcher window. | Input::GetPressed(KeyCode::W, window.id()) can select a window. |
| Physics | Physics.testCollision(a, b) queries body tables. | PhysicsObject::testCollision(other) queries typed objects. Apply the returned corrections in either language. |

Controls include right mouse drag to look, WASD to move, the wheel to adjust speed, Space to reset the cube, 1 through 3 to toggle lights, F to flip the panels, C for culling, M to switch materials, arrow keys to move the triangle, and Escape to close.

[Lua API](#lua-api) · [C++ API](#c-api)

## Lua API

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
| `Renderer.destroy(id)` | Release a mesh early. Returns false for a missing ID. The scene owns remaining meshes until shutdown. |
| `Renderer.camera(transform)` | Set the active perspective camera. Optional `fov` is vertical degrees, default 45. Near and far planes are 0.1 and 100. Call each frame to follow resizes. |
| `Renderer.rotate(vector, angles)` | Return a new vector rotated by Euler degrees using engine math. |
| `Renderer.background(rgb)` | Set the next clear color. |
| `Renderer.culling(enabled)` | Toggle backface culling, including one-sided panels. |

`"triangle"` and `"cube"` accept `side` (1). `"rectangle"` accepts `width` and `height` (1 each). `"prism"` accepts `radius` (0.5), `depth` (1) and `sides` (3 to 4096, default 3). Triangles and rectangles default to unlit materials. Cubes and prisms use lighting. Set `repeatU` and `repeatV` at creation for UV scale.

Material options include `color`, `ambient`, `diffuse`, `specular`, `shininess`, `opacity`, `texture` (2D), `wrap` (`"clamp"` or `"repeat"`) and `shader`. See [material defaults](#materials) and the [shader contract](#shader-contract).

#### Lights

`Renderer.ambient(rgb)` sets the global ambient color. `Renderer.addLight(options)` returns a light ID. Use `Renderer.removeLight(id)` to remove it and get a boolean success value. The scene holds up to 16 lights. Calling either ambient or addLight enables scene lighting. Removing the last light leaves ambient lighting active.

```lua
local sun = Renderer.addLight({
    type = "directional", rotation = {-36, 22, 0}, intensity = 0.85
})
```

Light types are `"directional"`, `"point"` and `"spot"`. All take `color` and `intensity`. Directional and spot lights aim down rotated local −Z. Point and spot lights use `position` and positive `range`. Spot half angles in degrees satisfy `0 <= inner < outer <= 90`.

### Lua Input

Use the case-sensitive [KeyCode names](SDK/include/event.hpp) as strings, including `"W"`, `"Digit1"`, `"Space"`, `"Left"` and `"MouseRight"`.

- `Input.GetDown(key)` and `Input.GetUp(key)` report press and release edges this frame. `Input.GetPressed(key)` reports held state.
- `local dx, dy = Input.GetMouseDelta()` reads relative motion. `Input.GetMouseScroll()` returns −1, 0 or 1.
- `Input.capture(true)` hides the cursor and enables relative mouse motion. Pass `false` to release it.
- `Input.close()` closes the window. Return from the callback after calling it.

### Lua Physics

Bodies are plain tables. Both queries use current values and leave the tables unchanged. Set `shape` and any transform fields, plus `velocity` in units per second, `mass` (default 1, zero is static) and `restitution` (0 to 1, default 0).

| Shape | Local geometry |
| --- | --- |
| `"sphere"` | `center` and `radius` (0.5) |
| `"aabb"` | `min` and `max` default to opposite corners of the centered unit cube. Stays axis aligned. |
| `"obb"` | `center` and `halfExtents` (0.5 per axis). Use `rotation` for orientation. |
| `"capsule"` | `start` and `finish` are hemisphere centers. `radius` defaults to 0.5. |

`Physics.overlaps(a, b)` returns a boolean. `Physics.testCollision(a, b)` returns `nil` for separated bodies or a self query. Otherwise it returns `normal`, `penetrationDepth`, `first` and `second`. The two responses follow argument order. Apply each body's correction and velocity change once if you want resolution.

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


## C++ API

The optional SDK supplies AtlasLib.hpp, the import library and the engine DLL. With the Visual Studio 18 Community x64 C++ toolchain installed, run the batch file from the Development directory. Give it your renamed workspace folder if needed.

~~~powershell
.\buildPlayground.bat "My Game"
.\build\playground\Release\Playground.exe
~~~

For your own CMake target, add SDK/ to CMAKE_PREFIX_PATH, use find_package(AtlasEngine CONFIG REQUIRED) and link Atlas::AtlasEngine. Use a compatible x64 MSVC toolchain and Release runtime. Keep the matching engine DLL and the native runtime dependencies from Runtime/ beside the executable when moving a native build to another machine. Lua packaging uses the launcher and Main.lua independently of this native build.

### First scene

This complete `main.cpp` draws the supplied brick image on a square. Press **F** to turn it around and **C** to toggle culling. With culling on, the back disappears. With culling off, the back shows a mirrored image.

```cpp
#include "AtlasLib.hpp"
#include <exception>
#include <iostream>

int main()
{
    try {
        Assets::setRoot(PLAYGROUND_ASSET_DIR);
        Window window("Textured square");
        Core::setBackfaceCulling(true);

        Viewer camera;
        camera.transform.position.z = 3.0f;
        auto wall = Renderer::rectangle(2.0f, 2.0f);
        wall.material.texture2D.image = Texture::load2D("TextTexture.jpg");

        bool flipped = false;
        while (EventBus::PollEvents()) {
            if (Input::GetDown(KeyCode::Escape)) break;

            if (Input::GetDown(KeyCode::C))
                Core::setBackfaceCulling(!Core::graphicsSettings().backfaceCulling);

            if (Input::GetDown(KeyCode::F)) {
                flipped = !flipped;
                const float yaw = flipped ? 180.0f : 0.0f;
                wall.transform.rotation = Math::fromEulerDegrees({0.0f, yaw, 0.0f});
            }

            if (!window.beginFrame()) continue;
            const auto size = window.pixelSize();
            camera.projection = Viewport::orthographic(size.x, size.y, 1.5f, 0.1f, 10.0f);
            wall.draw();
            window.present();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
```

Create the window first and keep it alive until the meshes, textures, shaders and shader compilers have been destroyed. Use the main thread. Load assets once before the loop. Transform and material edits persist, and each `draw()` applies only to the current frame.

The Playground CMake project defines `PLAYGROUND_ASSET_DIR` as its source directory’s `assets/` folder. In another application, pass your own asset directory to `Assets::setRoot()`. The default is `assets/` beneath the working directory. `Assets::resolve()` accepts either slash and rejects absolute paths and paths that escape the root.

### Meshes

Each factory creates a distinct, movable `Renderer`. Dimensions must be finite and positive. All four primitives include normals and UVs.

| Factory with defaults | Geometry | Default shading |
| --- | --- | --- |
| `Renderer::rectangle(1.0f, 1.0f)` | Centered XY plane, width and height, front toward +Z | Unlit 2D |
| `Renderer::triangle(1.0f)` | Equilateral XY triangle centered on its centroid, front toward +Z | Unlit 2D |
| `Renderer::cube(1.0f)` | Centered cube with one full image per face | Lit 3D |
| `Renderer::prism(0.5f, 1.0f, 3)` | Regular prism along Z, circumradius, depth and 3–4096 sides | Lit 3D |

`renderType()` reports the original `RenderType::TwoD` or `RenderType::ThreeD` choice. Both use world transforms, projection, depth and culling. `render()` is an alias for `draw()`. A renderer can be moved but cannot be copied or drawn after being moved from.

#### Custom triangles

Supply positions in local space and zero-based indices in groups of three. List each triangle counterclockwise as viewed from its front. The constructor uploads the data immediately.

```cpp
const std::vector<glm::vec3> points{
    {-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}
};
const std::vector<unsigned int> indices{0, 1, 2, 0, 2, 3};
const std::vector<Vector2> uv{{0, 0}, {1, 0}, {1, 1}, {0, 1}};

Renderer panel(points, indices, {}, RenderType::TwoD, uv);
panel.material.texture2D.image = Texture::load2D("TextTexture.jpg");
```

- The vector overload takes `points, indices, normals, type, texCoords`. Omit the last three for generated normals, 3D shading and generated UVs. Each supplied attribute array needs one entry per vertex.
- The raw array overload takes `points, pointCount, indices, indexCount, normals, type, texCoords`. Use `nullptr` for omitted attribute arrays. Counts are numbers of elements.
- Generated normals average adjacent face contributions by area. Split vertices to get hard edges or separate UVs at a seam. Generated UVs use the XY bounds in 2D and the two widest axes in 3D. A flat axis maps to 0.5.

### Materials

Assign a `Material` to change the whole surface. Change just `material.shader` to keep existing colors and textures. Copies share the underlying GPU images and programs, while individual settings remain editable.

```cpp
Material brick;
brick.texture2D.image = Texture::load2D("TextTexture.jpg");
brick.specularColor = {0.1f, 0.1f, 0.1f};
brick.shininess = 12.0f;

auto box = Renderer::cube();
box.material = brick;
box.lighting.direction = {-0.5f, -1.0f, -0.8f};
```

| Field | Default | Effect in built-in shaders |
| --- | --- | --- |
| `baseColor` | White | Multiplies sampled RGB. Use white for an untinted image. |
| `ambientColor` | 0.2 per channel | Indirect light response in 3D |
| `diffuseColor` | White | Directional light response in 3D |
| `specularColor` | 0.35 per channel | Highlight color in 3D |
| `shininess` | 32 | Higher values narrow highlights. Minimum 1. |
| `opacity` | 1 | Multiplies texture alpha. Range 0 to 1. |
| `texture2D`, `cubemap` | Empty | Independent image and sampling settings |
| `shader` | Type-specific built-in on a new renderer | An empty `Shader{}` falls back to the renderer's default shader. |

Use finite, nonnegative RGB values. For draws without scene lighting, each renderer uses its own `lighting.direction` (the world-space direction the light travels), `lighting.color`, and `lighting.ambientColor`. Use a finite, nonzero direction. The built-in 2D shader is unlit.

**`resetMaterial()` clears both texture slots** and restores the original shader and material defaults. It leaves the UV region, transform and lighting alone. For transparency, draw opaque meshes first, then transparent ones from farthest to nearest. Reduced opacity or a sampled image with translucent pixels enables blending and temporarily disables depth writes.

### Textures

`Texture::load2D("TextTexture.jpg")` loads the supplied image from the asset root. For a nested image use `Texture::load2D("textures/tex.png")`. Cubemap faces follow the same rule. `valid()`, `width()`, `height()` and `mipLevels()` report image information. Empty textures return false and zero. The supplied 447 × 447 brick image has nine levels including the original. Assign `Texture{}` to a slot's `image` to remove it.

#### Sampling and image regions

```cpp
auto& sampling = wall.material.texture2D.sampling;
sampling.wrapU = TextureWrap::Repeat;
sampling.wrapV = TextureWrap::Repeat;
sampling.minFilter = TextureFilter::Linear;
sampling.magFilter = TextureFilter::Nearest;
sampling.mipmap = MipmapFilter::Linear;
wall.uvRegion.scale = {2.0f, 2.0f}; // Two repeats on each axis.
```

| Setting | Choices | Default |
| --- | --- | --- |
| `wrapU`, `wrapV`, `wrapW` | `TextureWrap::ClampToEdge`, `Repeat`, `MirroredRepeat`. W applies to cubemaps. | ClampToEdge |
| `minFilter`, `magFilter` | `TextureFilter::Nearest` or `Linear` within an image level | Linear |
| `mipmap` | `MipmapFilter::Disabled` uses level zero, `Nearest` picks one level, `Linear` blends adjacent levels | Linear |

Mipmaps are generated on every load. Disabling mipmap sampling keeps the generated levels available. To get crisp pixel art, select nearest minification and magnification and disable mipmap sampling.

The built-ins sample `offset + uv * scale`. The origin is at the bottom left. Both values belong to the renderer, so you can share a material across sprites.

```cpp
// Select the upper-right tile of a 2 by 2 sheet.
wall.uvRegion.offset = {0.5f, 0.5f};
wall.uvRegion.scale = {0.5f, 0.5f};
// To return to the entire image, assign wall.uvRegion = UVRegion{};
```

Add padding around sprites to reduce bleeding from adjacent tiles when filtering. To mirror just the picture, use `offset = {1, 0}` and `scale = {-1, 1}` on the UV region. This preserves face winding.

#### Cubemaps

Provide six equally sized square images in +X, −X, +Y, −Y, +Z, −Z order. The example names stand for your own files.

```cpp
box.material.cubemap.image = Texture::loadCubemap({
    "right.png", "left.png", "top.png", "bottom.png", "front.png", "back.png"
});
```

The built-ins use local vertex position as the cubemap direction. Both image slots can be active, in which case their samples multiply. Clear the 2D slot to show the cubemap alone. Cubemap faces retain their native orientation. Assigning the wrong image type to a slot throws when drawn.

### Culling and depth

`Core` settings apply immediately to subsequent draws in every window. Create a window first. The engine starts with culling **off**. The playground and first scene explicitly turn it **on**.

```cpp
Core::setBackfaceCulling(true);
const auto saved = Core::graphicsSettings();

Core::setBackfaceCulling(false);
wall.draw(); // Show both sides of this plane.
Core::setGraphicsSettings(saved);
```

From +Z looking toward the origin, a default triangle or rectangle is front-facing. Turn it 180° around Y to see its back. Rotating around Z keeps the same side facing you. The GPU uses projected vertex order to identify the front. Mirroring an X or Y scale can reverse it. Changing normals affects lighting only.

Use a copy of `Core::graphicsSettings()` to change several fields together. Apply it with `Core::setGraphicsSettings(settings)`. `Core::resetGraphicsSettings()` restores all engine defaults.

| Field | Default | What to watch for |
| --- | --- | --- |
| `backfaceCulling` | `false` | When enabled, back-facing triangles disappear, including flat shapes seen from behind. |
| `frontFace` | `FrontFaceWinding::CounterClockwise` | `Clockwise` swaps front and back and changes the lit shader's normal orientation. |
| `depthTest` | `true` | Disabling makes overlaps depend on draw order and prevents depth writes. |
| `depthWrite` | `true` | Disabling can let later objects appear through earlier ones. Frame clears still reset depth. |
| `depthComparison` | `DepthComparison::Less` | `LessEqual` permits later fragments at equal depth to overwrite earlier ones. |
| `rasterMode` | `RasterMode::Fill` | `Wireframe` shows triangle edges, including diagonals. Filled textures disappear except along edges. |

### Scene lighting

Create a `SceneLighting` collection and pass it to each mesh that should use those lights. The built-in 3D shader sums their diffuse and specular contributions. An empty collection supplies ambient light only. Draw calls without a collection still use the mesh's directional fallback.

```cpp
SceneLighting lights;
lights.ambientColor = {0.3f, 0.3f, 0.4f};

Light sun{LightType::Directional};
sun.transform.rotation = Math::fromEulerDegrees({-40.0f, 25.0f, 0.0f});
lights.addLight(sun);

Light lamp{LightType::Point};
lamp.transform.position = {1.0f, 2.0f, 3.0f};
lamp.color = {1.0f, 0.65f, 0.35f};
lamp.intensity = 2.0f;
lamp.range = 5.0f;
const auto lampId = lights.addLight(lamp);

Light beam{LightType::Spot};
beam.transform.position = {0.0f, 0.0f, 4.0f};
beam.innerAngleDegrees = 15.0f;
beam.outerAngleDegrees = 25.0f;
lights.addLight(beam);

lights.light(lampId).transform.position.x += 0.5f;
box.draw(lights);

// Remove the lamp before future draws.
lights.removeLight(lampId);
```

| Type | Transform and parameters |
| --- | --- |
| `Directional` | Rotation aims light along local −Z. It reaches every surface regardless of distance. |
| `Point` | Position sets the origin. Brightness falls off to zero at `range`, in scene units. |
| `Spot` | Position and rotation aim a cone along local −Z. Light falls off with distance and fades between the inner and outer half angles. |

All lights have a finite, nonnegative RGB color and intensity. Scale is ignored. Point and spot lights require a positive finite range. Spot half angles must satisfy `0 <= inner < outer <= 90` degrees. Invalid light data used by a shader throws during drawing.

The scene owns a copy of each added light. Keep the returned ID for later edits and removal. Adding or removing lights can invalidate references from `light(id)`. A scene holds up to `SceneLighting::maxLights` (16). Adding another light at capacity throws `std::length_error`. Use `box.draw(lights, viewProjection, cameraPosition)` to supply the camera explicitly.

### Shaders

```cpp
ShaderCompiler shaders;
wall.material.shader = shaders.registerShader("shaders/example.atlas");
// Switch back later without losing the image.
wall.material.shader = ShaderCompiler::builtin2D();
```

`ShaderCompiler::builtin3D()` selects the lit 3D shader. `Shader::valid()` reports whether a handle references a compiled program. A compiler caches successful registrations by resolved path. Restart the scene or use a fresh compiler to pick up file changes.

Each `.atlas` file needs exactly one `#stage vertex` and one `#stage fragment` line, in either order. Before the first stage use only blank lines and `//` comments. Each stage contains its own GLSL source, normally starting with `#version 330 core`. The [supplied example](project/assets/shaders/example.atlas) shows both stages with a color gradient and optional image.

#### Shader contract

Declare only the inputs you use. Match the attribute locations and the exact uniform names and types below. The engine supplies their values on each draw.

| GLSL type | Name or location |
| --- | --- |
| `vec3` vertex inputs | Location 0 for position, 1 for normal |
| `vec2` vertex input | Location 2 for texture coordinates |
| `mat4` | `model`, `viewProjection` |
| `mat3` | `normalMatrix` |
| `vec3` | `cameraPosition`, `lightDirection`, `lightColor`, `lightAmbientColor` |
| `vec3` material fields | `material.baseColor`, `material.ambientColor`, `material.diffuseColor`, `material.specularColor` |
| `float` material fields | `material.shininess`, `material.opacity` |
| `vec2` | `uvOffset`, `uvScale` |
| `sampler2D`, `samplerCube` | `surfaceTexture`, `surfaceCubemap`, respectively |
| `bool` | `hasTexture2D`, `hasCubemap` |
| `int` | `sceneLightCount`. A negative value indicates a draw without a scene lighting collection. |
| `vec3` | `sceneAmbientColor` |
| `vec4[16]` | `sceneLightPositionType`. World position in XYZ, type in W (0 directional, 1 point, 2 spot). |
| `vec4[16]` | `sceneLightDirectionRange`. World-space travel direction in XYZ, range in W. |
| `vec4[16]` | `sceneLightColorIntensity`. RGB color in XYZ, intensity in W. |
| `vec4[16]` | `sceneLightSpotCosines`. Cosines of the inner and outer half angles in X and Y. |

Custom shaders opt into scene lighting by declaring and using these uniforms. Iterate over indices below `sceneLightCount`. A count of zero or less means there are no scene array entries to read. The legacy `lightDirection`, `lightColor`, and `lightAmbientColor` still carry the mesh's fallback values.

In the vertex stage use `viewProjection * model * vec4(position, 1.0)` for clip position. Pass `uvOffset + texCoord * uvScale` to the fragment stage. A custom shader must actually sample the image, for example with `hasTexture2D ? texture(surfaceTexture, surfaceUV) : vec4(1.0)`. Declare the material as a uniform struct named `material` as in the example.

Malformed sections, missing files, compilation and link failures raise exceptions. Keep the first scene's error handler to see the filename and any available line number or driver log.

### Transforms

```cpp
wall.transform.position = {0.5f, 0.0f, -1.0f};
wall.transform.rotation = Math::fromEulerDegrees({0.0f, 30.0f, 0.0f});
wall.transform.scale = {1.5f, 1.5f, 1.0f};
Vector angles = Math::toEulerDegrees(wall.transform.rotation);
```

`Transform{}` starts at the origin with identity rotation and unit scale. `matrix()` applies local scale, then rotation, then translation. Use nonzero scale on every axis for viewers and lit meshes. To reset an object, assign `Transform{}` to its `transform`.

- `Vector2` stores float X and Y. `Vector` (also `Vector3`) adds Z. A `Vector2` converts to `Vector` with Z zero. Use `to3D(z)`, `to2D()` or `toGlm()` for explicit conversions. A two-component scale assigned to a `Vector` sets Z to zero, so spell out all three scale components.
- `Quaternion` uses W, X, Y, Z order. Euler vectors require explicit conversion. `fromEulerDegrees` applies X, then Y, then Z. `toEulerDegrees` gives an equivalent set of angles, choosing Z zero at gimbal lock.
- `Math::add`, `multiply` by a scalar, `dot`, `length` and `normalize` support both vector sizes. `cross` takes 3D vectors. Normalizing a zero or nonfinite vector or quaternion throws.
- `Math::rotate` takes a 2D vector and counterclockwise degrees, or a 3D vector and quaternion. `Math::compose(left, right)` applies the right rotation first.
- `Math::radians`, `degrees`, `sin`, `cos` and `sqrt` use floats. Sine and cosine take radians.

### Viewers

A `Viewer` has a world `transform` and a `projection` matrix, initially identity. It looks along local −Z with +Y up. The first viewer activates automatically. `camera.activate()` or `Viewer::activate(camera)` replaces the global selection for every window. `Viewer::active()` returns a non-owning pointer. Deactivating or destroying the active viewer clears the selection.

For perspective, include `<glm/gtc/matrix_transform.hpp>` and update the projection after a successful `beginFrame()`.

```cpp
const auto pixels = window.pixelSize();
camera.projection = glm::perspective(
    Math::radians(45.0f), Viewport::aspectRatio(pixels.x, pixels.y), 0.1f, 100.0f);
```

`Viewport::orthographic(width, height, halfExtent, nearPlane, farPlane)` centers the view and applies the half extent to the shorter axis. Both viewport helpers require positive pixel dimensions. `viewMatrix()` inverts the camera transform, and `viewProjectionMatrix()` multiplies projection by view.

`wall.draw()` uses the active viewer. With none active it uses identity and a lighting camera position of (0, 0, 5). Use `wall.draw(camera.viewProjectionMatrix(), camera.transform.position.toGlm())` to override the viewer for one draw.

### Windows

`Window(title, width, height, flags)` defaults to 800 × 600 and `WindowFlags::Resizable`. Combine `Resizable`, `Borderless`, `Hidden`, `Fullscreen` and `AlwaysOnTop` with `|`, or use `WindowFlags::None`. `editFlags` replaces the entire mask. A platform error can leave earlier changes applied.

```cpp
Window preview("Preview", 640, 480, WindowFlags::Resizable | WindowFlags::Hidden);
preview.editFlags(preview.flags() & ~WindowFlags::Hidden);
```

Poll once, update once, then repeat the draw block for each target. `beginFrame()` selects the target, updates the viewport and clears to soft blue by default. Pass a custom RGBA clear color if desired. It returns false for closed, hidden, minimized or zero-size windows. `present()` swaps buffers. To select a target without clearing use `preview.select()` or `Window::select(preview)`.

`window.setVSync(true)` selects the window and requests a swap interval of one. Pass `false` to request immediate swaps. The method returns `false` if the driver declines the request. Selecting a closed window throws `std::logic_error`. The [Lua launcher](#lua-api) uses this method for its `window.vsync` setting.

`isOpen()` remains true for a hidden window. `close()` permanently retires that instance and releases its input. The close button closes the corresponding window, and application quit closes all windows. `id()` identifies a window in events and input queries.

### Input and events

Call `EventBus::PollEvents()` once per frame, even with multiple windows. It returns true while at least one window remains open. `Window::pollEvents()` is an alias. Calling both clears the first poll's events and advances the clock twice.

```cpp
const auto id = window.id();
if (Input::GetDown(KeyCode::MouseRight, id)) window.setRelativeMouseMode(true);
if (Input::GetUp(KeyCode::MouseRight, id)) window.setRelativeMouseMode(false);
if (Input::GetPressed(KeyCode::W, id))
    camera.transform.position.z -= 3.0f * Engine::GetDeltaTimeF();

const Vector2 motion = Input::GetMouseDelta(id);
const int wheel = Input::GetMouseScroll(id);
```

- `GetDown` reports the press edge, `GetUp` the release edge and `GetPressed` the held state. Omit the window ID or use zero to combine windows. Keyboard codes refer to physical keys. See [event.hpp](SDK/include/event.hpp) for the complete list.
- `GetMouseLeftDown`, `GetMouseMiddleDown`, `GetMouseRightDown`, `GetMouseBackDown` and `GetMouseForwardDown` are press shortcuts. Use `KeyCode::MouseRight` and the other mouse codes with the standard queries for holds and releases.
- `GetMouseDelta` returns summed movement since the last poll. Relative mode hides the pointer and enables continuous motion. `GetMouseScroll` gives the sign of net vertical movement, −1, 0 or +1. Read `MouseWheel` events for fractional or horizontal scrolling.

For individual events, `RetrieveResults()` returns a range in arrival order. Pass an `EventType` to filter. `RetrieveLatest()` accepts the same optional filter and returns a pointer or `nullptr`. `HasEvents(type)` tests presence. Reading events does not consume them.

```cpp
for (const auto& event : EventBus::RetrieveResults(EventType::MouseWheel)) {
    if (event.windowId == window.id())
        std::cout << event.x << ", " << event.y << '\n';
}
```

Events include `type`, `windowId` and `timestampNanoseconds`. Keyboard and button events carry `key`, with `repeat` for keyboard repeats. Window events can carry position or size in `data1` and `data2`. Mouse events use `x`, `y`, `deltaX` and `deltaY`. Enable `window.setTextInput(true)` for UTF-8 `TextInput` events in `event.text`.

Copy an `Event` if you need it after the next poll. Ranges and pointers expire at that poll or `EventBus::Reset()`, which also clears held input. Focus loss, hiding and minimizing release held controls.

### Time

`Engine::GetDeltaTime()` returns elapsed seconds as a double. `Engine::GetDeltaTimeF()` returns the same value as a float. All windows share the sample, and the first poll returns zero elapsed time. Multiply movement speed by this interval for frame-independent motion. Mouse delta already measures movement over the interval.

For an independent timer, keep a `FrameClock` and call `tick()` when that system updates. `deltaTime()` reads the latest sample. The first tick after creation or `reset()` returns zero.

### Primitive collision checks

Include `Collisions.hpp` and pass two shapes in the same coordinate space. A check returns `true` when the shapes overlap or touch. It can run before a window exists and only reads its inputs.

```cpp
#include "Collisions.hpp"

const Collisions::AABB wall{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
const Collisions::OBB crate{{1.25f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.5f}, Quaternion{}};
const bool touching = Collisions::checkAABBAgainstOBB(wall, crate);
```

| Shape | Fields in aggregate order |
| --- | --- |
| `Sphere` | Center and radius |
| `AABB` | Component-wise minimum and maximum corners |
| `OBB` | Center, local half extents and a quaternion that rotates the local axes into world space |
| `Capsule` | Start and end cap centers and radius |

All ten pairings have a named check in [Collisions.hpp](SDK/include/Collisions.hpp). For mixed shapes, pass them in the order named by the function. Zero dimensions are valid, and coincident capsule endpoints describe a sphere. Checks normalize finite nonzero OBB quaternions and throw `std::invalid_argument` for nonfinite values, negative dimensions, inverted AABB bounds or a zero quaternion. The result is an overlap boolean for the supplied positions. It does not resolve contact or check motion between positions.

### Colliders and physics objects

`Collision` owns one of the four primitives by value. Use `type()` to read its `CollisionType`, `overlaps(other)` for a boolean, and `contact(other)` for an optional world-space normal and penetration depth. Both methods accept transforms for the caller and the other collider, with identity defaults. The normal points in the direction the caller can move to separate, and touching produces a depth of zero.

A collider's coordinates are local to its object. AABBs use translation and per-axis scale while remaining axis-aligned. Spheres, OBBs, and capsules use translation, rotation, and uniform scale. Collider scales must be finite and nonnegative. Set OBB half extents directly when you need different dimensions along different axes. A contact may choose any valid separation direction when several are equivalent.

`PhysicsObject` owns a collider, a transform, linear velocity, mass, inverse mass, and restitution. Set mass with `setMass()` to update its reciprocal. A zero mass is immovable. Restitution ranges from 0 (remove the approaching normal velocity) to 1 (elastic response), and the lower of the two values governs the pair. The result splits position correction and velocity changes by inverse mass.

```cpp
#include "PhysicsObject.hpp"
#include "util.hpp"

PhysicsObject player(Collision{Collisions::Capsule{{0, -0.45f, 0}, {0, 0.45f, 0}, 0.28f}});
PhysicsObject wall(Collision{Collisions::AABB{Vector(-0.5f), Vector(0.5f)}}, 0.0f);
player.transform.position = {0.0f, 0.0f, 0.65f};
player.velocity = {0.0f, 0.0f, -3.0f};

if (const auto hit = player.testCollision(wall)) {
    player.transform.position = Math::add(player.transform.position, hit->first.positionCorrection);
    player.velocity = Math::add(player.velocity, hit->first.velocityChange);
}
```

`testCollision()` leaves both objects untouched. Apply `first` to the caller and `second` to the argument when you want both bodies to respond. A renderer can use the resulting transform by assignment in scene code. This is discrete, frictionless, pairwise response. Scene code owns movement, timestep management, and application of the result.
