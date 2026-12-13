# AtlasEngine

AtlasEngine is a C++17 shared library for windowing, input, rendering and collision queries. Lua is the primary language for authoring scenes. A separate launcher embeds Lua and calls the same public library used by native C++ applications. The prebuilt kits have separate guides for [Lua](../LuaDevelopment/api.md) and [C++](../CDevelopment/api.md).

## Source layout

| Path | Responsibility |
| --- | --- |
| [Engine/](Engine/) | Platform windows, OpenGL context lifetime, input and frame time, transforms and shared math |
| [Renderer/](Renderer/) | Meshes, cameras, shaders, materials, lighting, textures and draw state |
| [Physics/](Physics/) | Primitive intersections and pairwise collision responses |
| [include/](include/) | Public umbrella header and DLL export declarations |
| [Launcher/](Launcher/) | Lua VM host, script bindings and runtime installation |
| [_dependencies/](_dependencies/) | Vendored SDL, GLAD, GLM, stb_image and Lua |
| [CMakeLists.txt](CMakeLists.txt) | Composes the modules into the DLL and installs the native SDK |

Each module owns its source and headers. Renderer uses Engine for shared functionality and types. Physics uses the shared math types and is independent of rendering. SDL and OpenGL stay behind the library interfaces. The launcher links the installed SDK and builds Lua and luac from the same vendored Lua sources. Renderer behavior and scene assets are exercised by the two playgrounds in the development workspace.

Follow the [architecture contract](architecture.md) for source changes.

## Use the Lua development kit

In [LuaDevelopment](../LuaDevelopment/), run [setup.bat](../LuaDevelopment/setup.bat) to install LuaLS if missing and open the SDK in VS Code. The workspace contains [tasks](../LuaDevelopment/.vscode/tasks.json) for running the sample directly and packaging debug and release games. [AtlasLib.lua](../LuaDevelopment/Definitions/AtlasLib.lua) supplies editor declarations. Keep it outside the game directory and update it alongside the launcher and [Lua API guide](../LuaDevelopment/api.md#lua-api).

The launcher owns the primary window and a list of secondary windows. It polls once per frame, starts on the primary window and presents each drawn target once. Lua sees integer IDs and plain tables. The bindings copy event and collision values. Meshes and secondary windows are released while the primary context still exists.

## Build the engine and runtime

From this folder, run the all-in-one build with the Visual Studio 18 Community x64 C++ toolchain and its bundled CMake and Ninja.

~~~powershell
.\buildRuntime.bat
~~~

The script runs buildAtlas.bat to build AtlasEngine.dll and install build/atlas-sdk/. It then builds the launcher and Lua compiler and installs build/runtime/ with the DLLs, licenses and runtime checksum manifest. Run buildAtlas.bat on its own when you only need the native SDK.

Copy `build/runtime/` to `LuaDevelopment/Runtime/`. Copy `build/atlas-sdk/` to `CDevelopment/SDK/` and refresh the four Visual C++ runtime DLLs in `CDevelopment/Runtime/` from the same build.

Create `LuaDevelopment.zip` with `api.md`, `packager.py`, `setup.bat`, `.luarc.json`, `.vscode/`, `Definitions/`, `Runtime/` and `project/` under a `LuaDevelopment/` archive root. Create `CDevelopment.zip` with `api.md`, `buildPlayground.bat`, `execute.bat`, `Runtime/`, `SDK/` and `project/` under a `CDevelopment/` archive root. Keep tests, generated builds and caches out of both archives.

Run packaging and binding tests from the LuaDevelopment directory on a Windows desktop. The tests open temporary windows and compare the LuaLS declarations against the live runtime.

~~~powershell
python -B -m unittest discover -s tests -v
~~~

## Frame and ownership model

- **Startup.** On the main thread, the first `Window` creates the context, loads GLAD and enables depth testing. Later windows reuse that context. Selection changes the target and viewport. Viewer selection and graphics settings persist across windows.
- **Poll once.** `EventBus::PollEvents()` ticks the shared clock, clears transient input, translates events and handles close requests. The bus stores events in arrival order. Per-type first, latest, count and next indices allow filtered traversal without copying payloads. Views and pointers expire on the next poll or reset.
- **Update once.** Read input and advance the scene before drawing any window. Each window has separate input, and ID zero combines windows. Losing focus releases held inputs. The first frame has zero elapsed time.
- **Draw per window.** `beginFrame()` skips unavailable targets, selects the window and clears color and depth. The window temporarily enables depth writes if necessary. Set the projection from framebuffer pixels, draw each visible mesh, then call `present()`. Each draw immediately submits indexed triangles.
- **Shutdown.** Declare windows before GPU resources. A renderer uniquely owns its buffers and vertex array. Shader and texture copies share GPU state until the last reference dies. A compiler also retains registered shaders. Release all of them before the last window destroys the context. `close()` hides and retires a window while C++ destruction frees its resources.

## Following a draw

The DrawBuffer prepares one depth texture array per active scene. Directional lights use orthographic projections fitted to the scene bounds. Spotlights use their outer cone and range. Point lights and spotlights with half angles of 85° or more use six overlapping perspective views. Each participating light shades only its own direct contribution. The built-in shader projects receiver derivatives onto the selected face to compensate for slope during depth filtering.

Both light shadow flags gate participation. Materials independently control casting and receiving. A change to one projection refreshes its layers. Caster changes or array resizing invalidate all layers. Camera movement and filter changes reuse existing depth. Both playgrounds register the falling cube and textured floor. Press **Space** to repeat the drop and **1**, **2**, or **3** to toggle each light. See the [C++ shadow API](../CDevelopment/api.md#scene-shadows) and [Lua shadow API](../LuaDevelopment/api.md#scene-shadows).

Renderer owns a static draw buffer of borrowed meshes. A private Engine callback draws them at the end of a drawable window's frame, before the buffer swap. Both the native application and the Lua launcher use this same path through `Window::present()`.

### Geometry and visibility

The mesh constructor validates triangle indices and uploads interleaved position, normal and UV data at attribute locations 0, 1 and 2. Missing normals come from accumulated triangle cross products. Missing UVs come from the XY bounds for 2D or the two widest axes for 3D. Primitive factories supply UVs directly and duplicate vertices across hard edges and UV seams.

`Mesh::face` builds a fan from ordered corners. List corners counterclockwise as viewed from outside so the face normal and default winding agree. The triangle and rectangle each have one side facing +Z. Both use the same rasterizer state as 3D meshes. Culling depends on projected vertex order, independent of UVs, normals and the choice of lighting shader.

The model matrix applies scale, rotation and translation in that order. A viewer contributes `projection * inverse(viewer.transform.matrix())`. Shaders using `normalMatrix` receive the inverse transpose of the model's linear part. A singular scale cannot supply this matrix.

### Surface and shader state

`ShaderCompiler` splits a combined file into two stages, preserves line numbers, compiles and links, then checks active engine uniforms against expected types. Registered programs are cached by resolved asset path per compiler. Built-ins use weak references so cached programs can expire with the scene. To add a uniform, update `validateUniforms`, the upload or binding code, and the [shader contract](../CDevelopment/api.md#shader-contract) together.

Lit draws can take a `SceneLighting` collection. The renderer packs its directional, point, and spot parameters into uniform arrays for shaders that declare them. The built-in 3D shader sums the lights, while the built-in 2D shader stays unlit. The playground registers all three types and removes or re-adds them with the number keys.

`Texture::load2D` decodes RGBA pixels, reverses rows to match bottom-left UVs, uploads level zero and generates the mip chain. Cubemaps preserve native face orientation. Decoded memory is released after upload. Materials own sampling choices and image references. Renderers own the UV region, so two objects can use different parts of one image.

During a draw the renderer assigns separate sampler units to the 2D image and cubemap, applies material sampling and restores prior bindings afterward. The built-ins multiply the sampled colors. Images containing alpha below full opacity or a material opacity below one enable straight-alpha blending and suspend depth writes for that draw. `ScopedTransparency` restores the previous settings. Draw opaque objects first and sort transparent objects back to front in the scene.

## Diagnosing a change

| Symptom | First check |
| --- | --- |
| Old scene or no F/C hints in the title | Check the last successful build's printed path and the executable selected in VS Code. |
| The image is missing or tinted | Use the built-in 2D material, white base color and a full UV region. Check that a later material assignment did not clear the image. Custom shaders must sample it explicitly. |
| Shapes disappear after a transform | Disable culling temporarily, then inspect winding, mirrored scale and camera direction. Check the projection's near and far planes. |
| Transparent surfaces hide one another incorrectly | Check draw order, depth settings and alpha. The renderer does no scene sorting. |
| An error appears only briefly | Launch from PowerShell to retain the filename, shader stage or driver log printed by `main`. |

After changing rendering code, repeat the F/C sequence, resize the window, switch materials and inspect the moving cube. This checks the same texture through both built-in shaders and exercises state changes between adjacent draws.
