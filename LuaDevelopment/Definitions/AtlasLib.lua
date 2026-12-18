---@meta

-- Editor declarations for the Atlas launcher. The game never loads this file.
---@alias AtlasVector2 number[] Two numbers in X, Y order.
---@alias AtlasVector3 number[] Three numbers in X, Y, Z or RGB order.
---@alias AtlasQuaternion number[] Four numbers in W, X, Y, Z order.
---@alias AtlasMeshId integer
---@alias AtlasLightId integer
---@alias AtlasWindowId integer
---@alias AtlasKey
---| "A"
---| "B"
---| "C"
---| "D"
---| "E"
---| "F"
---| "G"
---| "H"
---| "I"
---| "J"
---| "K"
---| "L"
---| "M"
---| "N"
---| "O"
---| "P"
---| "Q"
---| "R"
---| "S"
---| "T"
---| "U"
---| "V"
---| "W"
---| "X"
---| "Y"
---| "Z"
---| "Digit0"
---| "Digit1"
---| "Digit2"
---| "Digit3"
---| "Digit4"
---| "Digit5"
---| "Digit6"
---| "Digit7"
---| "Digit8"
---| "Digit9"
---| "Escape"
---| "Enter"
---| "Tab"
---| "Space"
---| "Backspace"
---| "Delete"
---| "Insert"
---| "Home"
---| "End"
---| "PageUp"
---| "PageDown"
---| "Left"
---| "Right"
---| "Up"
---| "Down"
---| "LeftShift"
---| "RightShift"
---| "LeftControl"
---| "RightControl"
---| "LeftAlt"
---| "RightAlt"
---| "LeftSuper"
---| "RightSuper"
---| "CapsLock"
---| "NumLock"
---| "ScrollLock"
---| "F1"
---| "F2"
---| "F3"
---| "F4"
---| "F5"
---| "F6"
---| "F7"
---| "F8"
---| "F9"
---| "F10"
---| "F11"
---| "F12"
---| "Minus"
---| "Equals"
---| "LeftBracket"
---| "RightBracket"
---| "Backslash"
---| "Semicolon"
---| "Apostrophe"
---| "Grave"
---| "Comma"
---| "Period"
---| "Slash"
---| "PrintScreen"
---| "Pause"
---| "Keypad0"
---| "Keypad1"
---| "Keypad2"
---| "Keypad3"
---| "Keypad4"
---| "Keypad5"
---| "Keypad6"
---| "Keypad7"
---| "Keypad8"
---| "Keypad9"
---| "KeypadEnter"
---| "KeypadPlus"
---| "KeypadMinus"
---| "KeypadMultiply"
---| "KeypadDivide"
---| "KeypadDecimal"
---| "MouseLeft"
---| "MouseMiddle"
---| "MouseRight"
---| "MouseBack"
---| "MouseForward"

---@alias AtlasEventType
---| "Quit"
---| "WindowClose"
---| "WindowShown"
---| "WindowHidden"
---| "WindowMoved"
---| "WindowResized"
---| "WindowPixelSizeChanged"
---| "WindowMinimized"
---| "WindowMaximized"
---| "WindowRestored"
---| "FocusGained"
---| "FocusLost"
---| "MouseEntered"
---| "MouseLeft"
---| "WindowDestroyed"
---| "KeyDown"
---| "KeyUp"
---| "TextInput"
---| "MouseMoved"
---| "MouseDown"
---| "MouseUp"
---| "MouseWheel"

---@class AtlasWindowOptions
---@field title? string
---@field width? integer
---@field height? integer
---@field vsync? boolean
---@field flags? integer Combine WindowFlags values with |.

---@class AtlasScript
---@field Start? fun() Called once after window creation.
---@field Update? fun(deltaTime: number) Called once per frame with elapsed seconds.

---@class AtlasApplication
---@field window? AtlasWindowOptions
---@field scripts AtlasScript[] All Start callbacks run in order before the first Update.

---@class AtlasTransform
---@field position? AtlasVector3 World coordinates. Defaults to the origin.
---@field rotation? AtlasVector3 Euler degrees applied X, Y, Z.
---@field quaternion? AtlasQuaternion Supply instead of rotation.
---@field scale? AtlasVector3 Defaults to {1,1,1}.

---@class AtlasCamera : AtlasTransform
---@field fov? number Vertical angle in degrees, default 45.
---@field near? number Near clipping plane, default 0.1.
---@field far? number Far clipping plane, default 100.
---@field halfExtent? number Enables orthographic projection with this half-size on the shorter axis.

---@class AtlasCubemap
---@field positiveX string
---@field negativeX string
---@field positiveY string
---@field negativeY string
---@field positiveZ string
---@field negativeZ string

---@alias AtlasWrap "clamp"|"repeat"|"mirror"
---@alias AtlasFilter "linear"|"nearest"
Shader = {}

---Compile and cache a .atlas file under assets/. Returns its path for material or dispatch calls.
---@param path string
---@return string
function Shader.load(path) end

---@param path string
---@return boolean
function Shader.isCompute(path) end

---@param path string
---@return boolean
function Shader.hasGeometry(path) end

---Execute a compute shader and return a synchronized copy of the float array at binding 1.
---@param path string
---@param values number[]
---@param groupsX? integer Defaults to 1.
---@param groupsY? integer Defaults to 1.
---@param groupsZ? integer Defaults to 1.
---@return number[]
function Shader.dispatch(path, values, groupsX, groupsY, groupsZ) end

---@alias AtlasTextureSlot "texture"|"cubemap"|"normalMap"|"metallicMap"|"roughnessMap"|"occlusionMap"|"emissiveMap"
---@class AtlasMaterial : AtlasSampling
---@field metallic? number Metallic fraction, 0 to 1. Defaults to 0.
---@field roughness? number Perceptual roughness, 0 to 1. Defaults to 0.5.
---@field ambientOcclusion? number Ambient visibility, 0 to 1. Defaults to 1.
---@field normalScale? number Nonnegative normal XY multiplier. Defaults to 1.
---@field emissiveColor? AtlasVector3 Linear emission RGB. Defaults to black.
---@field emissiveStrength? number Nonnegative emission multiplier. Defaults to 1.
---@field normalMap? string Tangent-space +Y image.
---@field metallicMap? string Red channel multiplies metallic.
---@field roughnessMap? string Red channel multiplies roughness.
---@field occlusionMap? string Red channel multiplies ambientOcclusion.
---@field emissiveMap? string sRGB image multiplies emissiveColor.
---@field color? AtlasVector3 Base RGB color.
---@field ambient? AtlasVector3
---@field diffuse? AtlasVector3
---@field specular? AtlasVector3 Legacy custom shaders.
---@field shininess? number Legacy custom shaders. At least 1.
---@field opacity? number From 0 to 1.
---@field castShadows? boolean Allow an opaque 3D mesh to cast shadows. Defaults to true.
---@field receiveShadows? boolean Apply scene shadows to a 3D mesh. Defaults to true.
---@field shader? string Shader path relative to assets/.
---@field texture? string 2D image path relative to assets/.
---@field cubemap? AtlasCubemap|false Six square images under assets/. False clears this slot.

---@class AtlasSampling
---@field wrap? AtlasWrap Default for all axes.
---@field wrapU? AtlasWrap
---@field wrapV? AtlasWrap
---@field wrapW? AtlasWrap
---@field minFilter? AtlasFilter
---@field magFilter? AtlasFilter
---@field mipmap? "linear"|"nearest"|"disabled"

---@class AtlasMeshOptions : AtlasTransform, AtlasMaterial
---@field width? number Rectangle width.
---@field height? number Rectangle height.
---@field side? number Cube or triangle side.
---@field sides? integer Prism sides, 3 to 4096.
---@field radius? number Prism radius.
---@field depth? number Prism depth.
---@field repeatU? number Horizontal UV scale.
---@field repeatV? number Vertical UV scale.
---@field points? AtlasVector3[] Custom mesh vertices.
---@field indices? integer[] One-based triangle indices.
---@field normals? AtlasVector3[] One per vertex.
---@field texCoords? AtlasVector2[] One per vertex.
---@field renderType? "2D"|"3D" Custom mesh shading, default 3D.

---@class AtlasLightChanges : AtlasTransform
---@field type? "directional"|"point"|"spot"
---@field color? AtlasVector3
---@field intensity? number
---@field range? number Positive distance for point and spot lights.
---@field inner? number Inner cone half-angle in degrees.
---@field outer? number Outer cone half-angle in degrees.
---@field castShadows? boolean Allow shadow casters to block this light. Defaults to true.
---@field receiveShadows? boolean Apply occlusion to this light on receiving surfaces. Defaults to true.
---@field shadowStrength? number Amount of direct light removed, 0 to 1. Defaults to 1.
---@field shadowBias? number Normalized depth offset, 0 to 1. Defaults to 0.00005.
---@field shadowFilterRadius? integer Filter radius in texels, 0 to 2. Defaults to 1.

---@class AtlasLight : AtlasLightChanges
---@field type "directional"|"point"|"spot"

---@class AtlasFallbackLighting
---@field direction? AtlasVector3 World-space direction in which the light travels.
---@field color? AtlasVector3
---@field ambient? AtlasVector3

Renderer = {}

---Upload a mesh in Start or Update. Keep the returned ID for later draws.
---@param kind "cube"|"prism"|"triangle"|"rectangle"|"mesh"
---@param options? AtlasMeshOptions
---@return AtlasMeshId
function Renderer.create(kind, options) end

---Draw once this frame. Omitted transform and color persist.
---@param id AtlasMeshId
---@param transform? AtlasTransform
---@param color? AtlasVector3
function Renderer.draw(id, transform, color) end

---Draw this mesh automatically whenever a drawable window presents. Returns false for a duplicate.
---@param id AtlasMeshId
---@return boolean
function Renderer.RegisterRenderable(id) end

---Stop drawing the mesh automatically. Returns true if it was registered.
---@param id AtlasMeshId
---@return boolean
function Renderer.RemoveRenderable(id) end

---Remove all registrations without destroying the meshes.
function Renderer.PurgeDrawBuffer() end

---Replace the mesh's transform without drawing it.
---@param id AtlasMeshId
---@param transform AtlasTransform
function Renderer.setTransform(id, transform) end

---Release an owned mesh. Returns false if the ID no longer exists.
---@param id AtlasMeshId
---@return boolean
function Renderer.destroy(id) end

---Replace the material. Pass {} to restore built-in defaults.
---@param id AtlasMeshId
---@param options AtlasMaterial
function Renderer.material(id, options) end

---Change only RGB base color and keep all other material fields.
---@param id AtlasMeshId
---@param color AtlasVector3
function Renderer.setColor(id, color) end

---Change only supplied fields. Empty shader or texture paths reset those slots. Use false to clear a cubemap.
---@param id AtlasMeshId
---@param changes AtlasMaterial
function Renderer.updateMaterial(id, changes) end

---Change only supplied position, rotation or scale.
---@param id AtlasMeshId
---@param changes AtlasTransform
function Renderer.updateTransform(id, changes) end

---Change sampling for one slot without reloading its image.
---@param id AtlasMeshId
---@param slot AtlasTextureSlot
---@param changes AtlasSampling
function Renderer.setSampling(id, slot, changes) end

---Change only supplied fields on an existing scene light.
---@param id AtlasLightId
---@param changes AtlasLightChanges
function Renderer.editLight(id, changes) end

---In Update, prepare shadows for all enabled lights before immediate draws. Registered meshes do this automatically.
---@param casters AtlasMeshId[]
function Renderer.prepareShadows(casters) end

---@class AtlasDirectionalShadowOptions
---@field minimum AtlasVector3 Minimum world-space corner covering casters and receivers.
---@field maximum AtlasVector3 Maximum world-space corner covering casters and receivers.
---@field resolution? integer Square depth map side in pixels. Defaults to 1024.

---In Update, prepare one directional light's shadows after updating caster transforms and before drawing receivers.
---@param light AtlasLightId
---@param options AtlasDirectionalShadowOptions
---@param casters AtlasMeshId[]
function Renderer.prepareDirectionalShadow(light, options, casters) end

---@class AtlasShadowBounds
---@field layerBudget? integer Maximum shadow faces. Defaults to 96. Zero disables shadows.
---@field minimum? AtlasVector3 Minimum world-space corner. Defaults to {-10,-5,-10}.
---@field maximum? AtlasVector3 Maximum world-space corner. Defaults to {10,10,10}.
---@field resolution? integer Square map size. Defaults to 1024.

---Change the automatic DrawBuffer shadow settings. Omitted fields retain their current values.
---@param options AtlasShadowBounds
function Renderer.setShadowBounds(options) end

---Change per-mesh fallback lighting.
---@param id AtlasMeshId
---@param changes AtlasFallbackLighting
function Renderer.setLighting(id, changes) end

---Set normalized bottom-left UV offset and size without reloading the texture.
---@param id AtlasMeshId
---@param offset AtlasVector2
---@param scale AtlasVector2
function Renderer.uvRegion(id, offset, scale) end

---Return width, height and mip level count, or nil for an empty slot.
---@param id AtlasMeshId
---@param slot? AtlasTextureSlot
---@return integer? width, integer? height, integer? levels
function Renderer.textureSize(id, slot) end

---Activate the supplied camera for following draws. Reapply after resizes.
---@param options AtlasCamera
function Renderer.camera(options) end

---Rotate a 3D vector by Euler degrees.
---@param vector AtlasVector3
---@param angles AtlasVector3
---@return AtlasVector3
function Renderer.rotate(vector, angles) end

---Set the next clear color.
---@param rgb AtlasVector3
function Renderer.background(rgb) end

---Toggle backface culling for all meshes, including one-sided panels.
---@param enabled boolean
function Renderer.culling(enabled) end

---Set scene ambient light.
---@param rgb AtlasVector3
function Renderer.ambient(rgb) end

---Add a scene light. The GPU storage limit applies when drawing.
---@param options AtlasLight
---@return AtlasLightId
function Renderer.addLight(options) end

---Replace a light while keeping its ID.
---@param id AtlasLightId
---@param options AtlasLight
function Renderer.updateLight(id, options) end

---Remove a scene light. Returns false for an unknown ID.
---@param id AtlasLightId
---@return boolean
function Renderer.removeLight(id) end

---@class AtlasGraphics
---@field backfaceCulling? boolean
---@field depthTest? boolean
---@field depthWrite? boolean
---@field frontFace? "ccw"|"cw"
---@field depthComparison? "less"|"lessEqual"
---@field rasterMode? "fill"|"wireframe"

Core = {}

---Read a snapshot of shared graphics settings.
---@return AtlasGraphics
function Core.graphicsSettings() end

---Change only the supplied fields. Depth and winding affect all windows.
---@param settings AtlasGraphics
function Core.setGraphicsSettings(settings) end

---Restore the engine's initial graphics state.
function Core.resetGraphicsSettings() end

---@alias AtlasBodyId integer
---@class AtlasBody : AtlasTransform
---@field angularVelocity? AtlasVector3 World radians per second.
---@field friction? number Nonnegative surface coefficient, default 0.5.
---@field lockRotationX? boolean Block spin about world X at registration.
---@field lockRotationY? boolean Block spin about world Y at registration.
---@field lockRotationZ? boolean Block spin about world Z at registration.
---@field gravityFactor? number Simulation gravity multiplier. Defaults to 1.
---@field shape "sphere"|"aabb"|"obb"|"capsule"
---@field mass? number Zero makes a body static.
---@field restitution? number From 0 to 1.
---@field velocity? AtlasVector3 World units per second.
---@field center? AtlasVector3 Local sphere or OBB center.
---@field start? AtlasVector3 First local capsule cap center.
---@field finish? AtlasVector3 Second local capsule cap center.
---@field radius? number Sphere or capsule radius.
---@field min? AtlasVector3 Local AABB minimum.
---@field max? AtlasVector3 Local AABB maximum.
---@field halfExtents? AtlasVector3 Local OBB half-extents.

---@class AtlasContact
---@field normal AtlasVector3 Separation direction for the first body.
---@field penetrationDepth number

---@class AtlasResponse
---@field positionCorrection AtlasVector3
---@field velocityChange AtlasVector3

---@class AtlasCollision : AtlasContact
---@field first AtlasResponse
---@field second AtlasResponse

---@alias AtlasObjectId integer
GameObject = {}

---Create a registered mesh, a simulated body, or both. Body transform fields take precedence.
---@param kind? "cube"|"prism"|"triangle"|"rectangle"|"mesh"
---@param mesh? AtlasMeshOptions
---@param body? AtlasBody
---@return AtlasObjectId
function GameObject.create(kind, mesh, body) end

---Unregister and release both components. Returns false for a stale ID.
---@param id AtlasObjectId
---@return boolean
function GameObject.destroy(id) end

---Borrow the mesh ID for Renderer calls until the object is destroyed.
---@param id AtlasObjectId
---@return AtlasMeshId?
function GameObject.renderable(id) end

---Borrow the live simulation ID for Physics calls until removal.
---@param id AtlasObjectId
---@return AtlasBodyId?
function GameObject.bodyId(id) end

---Show or hide the mesh while simulation continues.
---@param id AtlasObjectId
---@param visible boolean
function GameObject.setVisible(id, visible) end

---Read a snapshot with position, quaternion and scale.
---@param id AtlasObjectId
---@return AtlasTransform
function GameObject.getTransform(id) end

---Change selected transform fields on both components.
---@param id AtlasObjectId
---@param changes AtlasTransform
function GameObject.setTransform(id, changes) end

---Attach or replace physics at the current pose. Pass nil to detach.
---@param id AtlasObjectId
---@param body AtlasBody?
function GameObject.setPhysicsObject(id, body) end

---Change the mesh tint.
---@param id AtlasObjectId
---@param color AtlasVector3
function GameObject.setColor(id, color) end

---Patch selected surface properties.
---@param id AtlasObjectId
---@param changes AtlasMaterial
function GameObject.updateMaterial(id, changes) end

---Read a snapshot of the body's current motion.
---@param id AtlasObjectId
---@return AtlasVector3 position
---@return AtlasVector3 velocity
---@return AtlasQuaternion quaternion
---@return AtlasVector3 angularVelocity
function GameObject.bodyMotion(id) end

---Set linear velocity in scene units per second.
---@param id AtlasObjectId
---@param velocity AtlasVector3
function GameObject.setVelocity(id, velocity) end

---Set world spin in radians per second.
---@param id AtlasObjectId
---@param spin AtlasVector3
function GameObject.setAngularVelocity(id, spin) end

---Change contact friction.
---@param id AtlasObjectId
---@param friction number
function GameObject.setFriction(id, friction) end

---Teleport, restore initial orientation and clear spin.
---@param id AtlasObjectId
---@param position AtlasVector3
---@param velocity? AtlasVector3
function GameObject.resetBody(id, position, velocity) end

---Check solver contact between two GameObjects during the last substep.
---@param first AtlasObjectId
---@param second AtlasObjectId
---@return boolean
function GameObject.hadContact(first, second) end

Physics = {}

---Replace a simulated body with a full description, preserving its ID and any GameObject link.
---@param id AtlasBodyId
---@param body AtlasBody
function Physics.replaceBody(id, body) end

---Remove every body from this scene and detach GameObjects at their last poses.
function Physics.clear() end

---Copy a positive-volume body into the scene world.
---@param body AtlasBody
---@return AtlasBodyId
function Physics.addBody(body) end

---Release a body. Returns false for an unknown ID.
---@param id AtlasBodyId
---@return boolean
function Physics.removeBody(id) end

---Read a snapshot of world position and linear velocity.
---@param id AtlasBodyId
---@return AtlasVector3 position
---@return AtlasVector3 velocity
---@return AtlasQuaternion quaternion
---@return AtlasVector3 angularVelocity
function Physics.bodyMotion(id) end

---Set a dynamic body's velocity in scene units per second.
---@param id AtlasBodyId
---@param velocity AtlasVector3
function Physics.setVelocity(id, velocity) end

---Set world spin in radians per second. Locked axes discard their components.
---@param id AtlasBodyId
---@param angularVelocity AtlasVector3
function Physics.setAngularVelocity(id, angularVelocity) end

---Change a static or dynamic surface's nonnegative friction.
---@param id AtlasBodyId
---@param friction number
function Physics.setFriction(id, friction) end

---Teleport, restore initial orientation and clear spin. Omit velocity to reset to rest.
---@param id AtlasBodyId
---@param position AtlasVector3
---@param velocity? AtlasVector3
function Physics.resetBody(id, position, velocity) end

---Simulate all bodies for 0 to 1 second, using substeps of at most 1/120 second.
---@param seconds number
function Physics.step(seconds) end

---Check for solver contact in the last simulation substep.
---@param first AtlasBodyId
---@param second AtlasBodyId
---@return boolean
function Physics.hadContact(first, second) end

---Test for overlap or touching without changing either body.
---@param a AtlasBody
---@param b AtlasBody
---@return boolean
function Physics.overlaps(a, b) end

---Return contact geometry for overlapping bodies, including static bodies.
---@param a AtlasBody
---@param b AtlasBody
---@return AtlasContact?
function Physics.contact(a, b) end

---Compute both responses. Apply the returned changes once in your script.
---@param a AtlasBody
---@param b AtlasBody
---@return AtlasCollision?
function Physics.testCollision(a, b) end

Input = {}

---True on the frame a key or mouse button goes down in the selected window.
---@param key AtlasKey
---@return boolean
function Input.GetDown(key) end

---True on the release frame.
---@param key AtlasKey
---@return boolean
function Input.GetUp(key) end

---True while held.
---@param key AtlasKey
---@return boolean
function Input.GetPressed(key) end

---Relative mouse movement accumulated this frame.
---@return number dx, number dy
function Input.GetMouseDelta() end

---Signed wheel direction this frame.
---@return -1|0|1
function Input.GetMouseScroll() end

---Capture relative mouse motion or release the cursor.
---@param enabled boolean
function Input.capture(enabled) end

---Close the selected window. Closing the main window ends the game.
function Input.close() end

---@class AtlasEvent
---@field type AtlasEventType
---@field windowId integer Zero for application-wide events.
---@field timestampNanoseconds integer
---@field key AtlasKey|"Unknown"
---@field isRepeat boolean
---@field data1 integer Window X, width or mouse click count.
---@field data2 integer Window Y or height.
---@field x number
---@field y number
---@field deltaX number
---@field deltaY number
---@field text string UTF-8 text for TextInput events.

EventBus = {}

---Copy this frame's events in arrival order. The launcher polls once automatically.
---@param eventType? AtlasEventType
---@return AtlasEvent[]
function EventBus.RetrieveResults(eventType) end

---Copy the most recent matching event from this frame, if present.
---@param eventType? AtlasEventType
---@return AtlasEvent?
function EventBus.RetrieveLatest(eventType) end

---Check whether a matching event occurred this frame.
---@param eventType AtlasEventType
---@return boolean
function EventBus.HasEvents(eventType) end

---Combine these integer flags with Lua's bitwise OR operator.
WindowFlags = {
    None = 0,
    Resizable = 1,
    Borderless = 2,
    Hidden = 4,
    Fullscreen = 8,
    AlwaysOnTop = 16
}

Window = {}

---Get the primary window created from Main.lua.
---@return AtlasWindowId
function Window.main() end

---Get the currently selected window ID.
---@return AtlasWindowId
function Window.id() end

---Create a secondary window. Select its ID to draw into it.
---@param options AtlasWindowOptions
---@return AtlasWindowId
function Window.create(options) end

---Select the target for drawing, camera dimensions and input. Each frame starts on the primary.
---@param id AtlasWindowId
function Window.select(id) end

---Test the supplied or currently selected window.
---@param id? AtlasWindowId
---@return boolean
function Window.isOpen(id) end

---Close the selected window. Closing the primary ends the game.
function Window.close() end

---Read the selected window's framebuffer dimensions in pixels.
---@return integer width, integer height
function Window.pixelSize() end

---Read the current WindowFlags mask.
---@return integer
function Window.flags() end

---Replace the selected window's flags.
---@param mask integer
function Window.editFlags(mask) end

---Request vertical synchronization. Returns false if the driver declines.
---@param enabled boolean
---@return boolean
function Window.setVSync(enabled) end

---Enable or disable TextInput events for the selected window.
---@param enabled boolean
function Window.setTextInput(enabled) end

Engine = {}

---Read the current frame interval in seconds, matching Update's argument.
---@return number
function Engine.GetDeltaTime() end

---Read the frame interval rounded to single precision.
---@return number
function Engine.GetDeltaTimeF() end

Math = {}

---Add two vectors with the same dimension.
---@param a AtlasVector2|AtlasVector3
---@param b AtlasVector2|AtlasVector3
---@return AtlasVector2|AtlasVector3
function Math.add(a, b) end

---Scale a vector without modifying it.
---@param vector AtlasVector2|AtlasVector3
---@param factor number
---@return AtlasVector2|AtlasVector3
function Math.multiply(vector, factor) end

---Dot product of two vectors with the same dimension.
---@param a AtlasVector2|AtlasVector3
---@param b AtlasVector2|AtlasVector3
---@return number
function Math.dot(a, b) end

---Right-handed cross product.
---@param a AtlasVector3
---@param b AtlasVector3
---@return AtlasVector3
function Math.cross(a, b) end

---Euclidean length.
---@param vector AtlasVector2|AtlasVector3
---@return number
function Math.length(vector) end

---Return a unit vector or quaternion. A zero input raises an error.
---@param value AtlasVector2|AtlasVector3|AtlasQuaternion
---@return AtlasVector2|AtlasVector3|AtlasQuaternion
function Math.normalize(value) end

---Combine quaternion rotations, applying the right rotation first.
---@param left AtlasQuaternion
---@param right AtlasQuaternion
---@return AtlasQuaternion
function Math.compose(left, right) end

---Rotate an XY vector by degrees or a 3D vector by a quaternion.
---@overload fun(vector: AtlasVector2, degrees: number): AtlasVector2
---@param vector AtlasVector3
---@param rotation AtlasQuaternion
---@return AtlasVector3
function Math.rotate(vector, rotation) end

---Convert XYZ Euler degrees to a WXYZ quaternion.
---@param degrees AtlasVector3
---@return AtlasQuaternion
function Math.fromEulerDegrees(degrees) end

---Return equivalent XYZ Euler angles in degrees.
---@param rotation AtlasQuaternion
---@return AtlasVector3
function Math.toEulerDegrees(rotation) end

---Convert degrees to radians.
---@param degrees number
---@return number
function Math.radians(degrees) end

---Convert radians to degrees.
---@param radians number
---@return number
function Math.degrees(radians) end

---Sine of an angle in radians.
---@param radians number
---@return number
function Math.sin(radians) end

---Cosine of an angle in radians.
---@param radians number
---@return number
function Math.cos(radians) end

---Single-precision square root.
---@param value number
---@return number
function Math.sqrt(value) end
