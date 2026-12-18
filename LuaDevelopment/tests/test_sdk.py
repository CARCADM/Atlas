"""Check the editor declarations against the precompiled Lua host on Windows."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
LUA = ROOT / "Runtime/Launcher.exe"


@unittest.skipUnless(os.name == "nt", "The Atlas runtime targets Windows x64")
class AtlasSDK(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="Atlas SDK ")
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.project = self.root / "Test Scene"
        (self.project / "assets").mkdir(parents=True)

    def run_command(self, *args):
        result = subprocess.run(args, cwd=self.root, text=True, capture_output=True, timeout=18)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def test_definitions_match_the_runtime(self):
        for path in [ROOT / ".luarc.json", *(ROOT / ".vscode").glob("*.json")]:
            json.loads(path.read_text(encoding="utf-8"))
        library = ROOT / "Definitions/AtlasLib.lua"
        self.run_command(ROOT / "Runtime/luac.exe", "-p", library)
        definitions = library.read_text(encoding="utf-8")
        expected = re.findall(r"^function (\w+\.\w+)\(", definitions, re.MULTILINE)
        self.assertEqual(len(set(expected)), len(expected))
        tables = sorted({name.split(".")[0] for name in expected})
        self.assertEqual(tables, ["Core", "Engine", "EventBus", "GameObject", "Input", "Math", "Physics", "Renderer", "Shader", "Window"])
        script = """
            for _, name in ipairs(%s) do
                for method, fn in pairs(_G[name]) do
                    assert(type(fn) == "function")
                    print(name .. "." .. method)
                end
            end
            return {window={flags=WindowFlags.Hidden},scripts={{Start=Input.close}}}
        """ % ("{" + ",".join(map(json.dumps, tables)) + "}")
        (self.project / "Main.lua").write_text(script, encoding="utf-8")
        self.assertCountEqual(expected, self.run_command(LUA, self.project).splitlines())

    def test_shader_stages_pbr_and_dynamic_lights(self):
        assets = self.project / "assets"
        shaders = ROOT / "project/assets/shaders"
        for name in ["marker.atlas", "roughness.atlas"]:
            (assets / name).write_bytes((shaders / name).read_bytes())
        (assets / "surface.ppm").write_bytes(b"P6\n1 1\n255\n\x80\x80\xff")
        (assets / "mixed.atlas").write_text("#stage compute\\n#stage vertex")
        (assets / "duplicate.atlas").write_text("#stage geometry\\n#stage geometry")
        (assets / "empty.atlas").write_text("#stage compute\\n")
        (assets / "broken.atlas").write_text("#stage compute\\n#version 430 core\\nbad code")
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            local mesh, light, marker
            function scene.Start()
                local compute = Shader.load("roughness.atlas")
                marker = Shader.load("marker.atlas")
                assert(Shader.isCompute(compute) and not Shader.hasGeometry(compute))
                assert(Shader.hasGeometry(marker) and not Shader.isCompute(marker))
                local data = Shader.dispatch(compute, {0, 0.5, 1}, 1)
                assert(math.abs(data[1]-0.12)<1e-5 and math.abs(data[3]-0.90)<1e-5)
                assert(not pcall(Shader.dispatch, marker, {1}))
                assert(not pcall(Shader.dispatch, compute, {}))
                assert(not pcall(Shader.dispatch, compute, {1}, 0))
                for _, name in ipairs({"mixed", "duplicate", "empty", "broken", "missing"}) do
                    local ok, message = pcall(Shader.load, name .. ".atlas")
                    assert(not ok and message:find(name .. ".atlas", 1, true))
                end
                Renderer.setShadowBounds({layerBudget=1, resolution=128})
                assert(not pcall(Renderer.setShadowBounds, {layerBudget=-1}))
                for i=1,40 do
                    light = Renderer.addLight({type="point",position={0,1,2},intensity=0.1})
                end
                Renderer.addLight({type="directional"})
                mesh = GameObject.create("cube", {metallic=0.6, roughness=data[2], normalScale=0.4,
                    ambientOcclusion=0.8, emissiveColor={1,0,0}, emissiveStrength=0.2})
                assert(not pcall(GameObject.updateMaterial, mesh, {shader=compute}))
                assert(not pcall(GameObject.updateMaterial, mesh, {metallic=1.2}))
                for _, key in ipairs({"normalMap","metallicMap","roughnessMap","occlusionMap","emissiveMap"}) do
                    GameObject.updateMaterial(mesh, {[key]="surface.ppm"})
                    local id = GameObject.renderable(mesh)
                    Renderer.setSampling(id,key,{wrap="repeat"})
                    assert(Renderer.textureSize(id,key)==1)
                end
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    assert(Renderer.removeLight(light))
                    GameObject.updateMaterial(mesh, {shader=marker})
                elseif frame == 3 then
                    GameObject.updateMaterial(mesh, {shader="",normalMap="",receiveShadows=false})
                elseif frame == 4 then
                    print("shader checks passed")
                    Window.close()
                end
            end
            return {window={width=240,height=160},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("shader checks passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("shader checks passed", self.run_command(output / "Test Scene.exe"))

    def test_bindings_in_source_and_packaged_game(self):
        (self.project / "assets/face.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x80\x00")
        (self.project / "Main.lua").write_text("""
            local scene = {}
            local frame, window, mesh, sun, point, caster = 0
            local rotation = Math.fromEulerDegrees({0,0,90})
            assert(math.abs(Math.rotate({1,0,0},rotation)[2] - 1) < 0.0001)
            assert(math.abs(Math.toEulerDegrees(rotation)[3] - 90) < 0.001)
            assert(Math.compose(rotation,{1,0,0,0})[4] > 0.7)
            assert(Math.length({3,4}) == 5 and Math.add({1,2},{0,1})[2] == 3)
            assert(Math.multiply({1,2,3},2)[3] == 6)
            assert(Math.cross({1,0,0},{0,1,0})[3] == 1 and Math.dot({0,1},{0,2}) == 2)
            assert(not pcall(Math.normalize,{0,0,0}))
            assert(not pcall(Math.rotate,{1,2,3},{0,90,0}))
            assert(not pcall(Window.create,{}))

            function scene.Start()
                local main = Window.main()
                assert(Window.id() == main and Window.isOpen(main))
                local w, h = Window.pixelSize()
                assert(w > 0 and h > 0)
                Window.setTextInput(true)
                Window.setTextInput(false)
                assert(type(Window.setVSync(false)) == "boolean")
                window = Window.create({title="Atlas extra", width=240, height=180,
                                        flags=WindowFlags.Hidden | WindowFlags.Resizable})
                assert(Window.id() == main and Window.isOpen(window))
                Window.select(window)
                assert(Window.flags() & WindowFlags.Hidden ~= 0)
                Window.editFlags(WindowFlags.Resizable)
                Window.select(main)
                Core.setGraphicsSettings({depthWrite=false, rasterMode="wireframe",
                    frontFace="cw", depthComparison="lessEqual", backfaceCulling=true})
                local state = Core.graphicsSettings()
                assert(not state.depthWrite and state.frontFace == "cw" and state.rasterMode == "wireframe")
                assert(not pcall(Core.setGraphicsSettings,{frontFace="bad"}))
                Core.resetGraphicsSettings()
                assert(Core.graphicsSettings().depthWrite)
                local light = Renderer.addLight({type="spot"})
                Renderer.updateLight(light, {type="point", position={0,2,1}})
                Renderer.editLight(light, {intensity=0.5})
                assert(Renderer.removeLight(light))
                assert(not pcall(Renderer.updateLight,light,{type="point"}))
                local shape = {points={{0,0,0},{1,0,0},{0,1,0}}, indices={1,2,3},
                    texCoords={{0,0},{1,0},{0,1}}, texture="face.ppm", wrap="mirror",
                    minFilter="nearest", magFilter="linear", mipmap="disabled", renderType="2D"}
                mesh = Renderer.create("mesh",shape)
                shape.indices[1] = 0
                assert(not pcall(Renderer.create,"mesh",shape))
                assert(not pcall(Renderer.material,mesh,{wrap="bad"}))
                assert(Renderer.textureSize(mesh) == 1)
                Renderer.setColor(mesh, {0.4,0.5,0.6})
                assert(not pcall(Renderer.setColor,mesh,{-1,0,0}))
                Renderer.updateMaterial(mesh, {opacity=0.8})
                Renderer.setSampling(mesh, "texture", {mipmap="nearest"})
                assert(not pcall(Renderer.updateMaterial,mesh,{texture="missing.ppm", opacity=0.5}))
                assert(Renderer.textureSize(mesh) == 1)
                Renderer.setTransform(mesh, {quaternion=rotation, scale={0.5,0.5,0.5}})
                Renderer.updateTransform(mesh, {position={0,0,0}})
                Renderer.setLighting(mesh, {ambient={0.3,0.3,0.3}})
                Renderer.uvRegion(mesh,{0.25,0},{0.5,1})
                local faces = {}
                for _, name in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                    faces[name] = "face.ppm"
                end
                local cube = Renderer.create("cube",{cubemap=faces})
                local width, height, levels = Renderer.textureSize(cube,"cubemap")
                assert(width == 1 and height == 1 and levels == 1 and Renderer.textureSize(cube) == nil)
                Renderer.updateMaterial(cube, {cubemap=false})
                assert(Renderer.textureSize(cube,"cubemap") == nil)
                Renderer.destroy(cube)
                caster = Renderer.create("cube", {position={0,1,0}})
                sun = Renderer.addLight({type="directional", rotation={-45,0,0}})
                point = Renderer.addLight({type="point", position={0,2,0}})
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,{}, {caster}))
                local hit = Physics.contact({shape="aabb"},{shape="sphere",position={0.75,0,0}})
                assert(hit and hit.penetrationDepth > 0 and hit.normal[1] < 0)
            end

            function scene.Update(dt)
                frame = frame + 1
                assert(dt == Engine.GetDeltaTime() and Engine.GetDeltaTimeF() >= 0)
                assert(Window.id() == Window.main())
                local events = EventBus.RetrieveResults()
                local last = EventBus.RetrieveLatest()
                assert((last == nil) == (#events == 0))
                if last then assert(events[#events].type == last.type) end
                assert(EventBus.HasEvents("KeyUp") == (#EventBus.RetrieveResults("KeyUp") > 0))
                assert(not pcall(EventBus.HasEvents,"bad"))
                Renderer.camera({halfExtent=2, position={0,0,5}, near=0, far=10})
                local bounds = {minimum={-3,-1,-3}, maximum={3,3,3}, resolution=128}
                assert(not pcall(Renderer.prepareDirectionalShadow,point,bounds,{caster}))
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,bounds,{-1}))
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,
                    {minimum={0,0,0},maximum={0,1,1}},{caster}))
                Renderer.updateTransform(caster, {position={frame/4,1,0}})
                Renderer.prepareDirectionalShadow(sun,bounds,{caster})
                Renderer.draw(caster)
                Renderer.draw(mesh)
                if frame < 3 then
                    Window.select(window)
                    Renderer.draw(mesh)
                    Window.select(Window.main())
                    Renderer.draw(mesh)
                else
                    Window.select(window)
                    Window.close()
                    assert(not Window.isOpen(window) and Window.id() == Window.main())
                    assert(not pcall(Window.select,window))
                    assert(Renderer.destroy(mesh))
                    print("finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240,flags=WindowFlags.Resizable},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("finished", self.run_command(output / "Test Scene.exe"))

    def test_draw_buffer_lifecycle_and_automatic_draw(self):
        entry = self.project / "Main.lua"
        entry.write_text("""
            local scene = {}
            local frame, mesh = 0
            function scene.Start()
                mesh = Renderer.create("rectangle", {opacity=2})
                local removed = Renderer.create("rectangle", {opacity=2})
                local destroyed = Renderer.create("rectangle", {opacity=2})
                assert(Renderer.RegisterRenderable(mesh))
                assert(not Renderer.RegisterRenderable(mesh))
                assert(Renderer.RegisterRenderable(removed))
                assert(Renderer.RemoveRenderable(removed))
                assert(not Renderer.RemoveRenderable(removed))
                assert(Renderer.RegisterRenderable(destroyed))
                assert(Renderer.destroy(destroyed))
                Renderer.PurgeDrawBuffer()
                assert(not Renderer.RemoveRenderable(mesh))
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    Renderer.setTransform(mesh, {position={0.25,0,0}})
                    assert(Renderer.RegisterRenderable(mesh))
                    Renderer.material(mesh, {opacity=1})
                elseif frame == 4 then
                    assert(Renderer.RemoveRenderable(mesh))
                    print("draw buffer lifecycle finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("draw buffer lifecycle finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("draw buffer lifecycle finished", self.run_command(output / "Test Scene.exe"))

        # Drawing an invalid registered mesh must fail at presentation even with no explicit draw call.
        entry.write_text("""
            return {window={width=320,height=240},scripts={{Start=function()
                local mesh = Renderer.create("rectangle", {opacity=2})
                assert(Renderer.RegisterRenderable(mesh))
            end}}}
        """, encoding="utf-8")
        result = subprocess.run([LUA, self.project], cwd=self.root, text=True,
                                capture_output=True, timeout=18)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("opacity in [0,1]", result.stderr)

    def test_game_object_lifetime_and_direct_access(self):
        (self.project / "Main.lua").write_text("""
            local scene = {}
            local box, controller, visual
            local frame = 0
            function scene.Start()
                assert(not pcall(GameObject.create))
                assert(not pcall(GameObject.create, "cube", {}, {shape="sphere", radius=-1}))
                box = GameObject.create("cube", {position={0,1,0}}, {shape="obb", gravityFactor=0})
                controller = GameObject.create(nil, nil, {shape="capsule", position={4,0,0}})
                visual = GameObject.create("triangle")
                assert(not GameObject.renderable(controller) and not GameObject.bodyId(visual))
                assert(not Renderer.RegisterRenderable(GameObject.renderable(box)))
                assert(not Renderer.destroy(GameObject.renderable(box)))
                GameObject.setVisible(box,false)
                assert(Renderer.RegisterRenderable(GameObject.renderable(box)))
                GameObject.setColor(box, {1,0,0})
                GameObject.updateMaterial(box, {castShadows=false})
                GameObject.setVelocity(box, {1,0,0})
                GameObject.setAngularVelocity(box, {0,2,0})
            end
            function scene.Update()
                frame = frame + 1
                local id = GameObject.bodyId(box)
                if frame == 1 then
                    Physics.step(0.25)
                    local pose = GameObject.getTransform(box)
                    assert(math.abs(pose.position[1]-0.25)<0.001 and pose.position[2]==1)
                    assert(pose.quaternion[3] > 0.2)
                    GameObject.setTransform(box, {position={2,3,0}})
                    local pos, vel = Physics.bodyMotion(id)
                    assert(pos[2]==3 and vel[1]==1)
                    assert(not pcall(GameObject.setTransform,box,{scale={0,0,0}}))
                    assert(GameObject.bodyId(box)==id and Physics.bodyMotion(id)[2]==3)
                    Physics.resetBody(id, {2,5,0})
                    assert(GameObject.getTransform(box).position[2]==5)
                    Physics.replaceBody(id,{shape="sphere",position={3,0,0}})
                    assert(GameObject.getTransform(box).position[1]==3)
                    assert(not GameObject.hadContact(box,controller))
                else
                    assert(Physics.removeBody(id) and not GameObject.bodyId(box))
                    GameObject.setPhysicsObject(box,{shape="sphere"})
                    assert(GameObject.getTransform(box).position[1]==3)
                    local newId = GameObject.bodyId(box)
                    local mesh = GameObject.renderable(box)
                    assert(GameObject.destroy(box) and not GameObject.destroy(box))
                    assert(not Physics.removeBody(newId) and not pcall(Renderer.draw,mesh))
                    GameObject.setPhysicsObject(visual,{shape="aabb",mass=0})
                    Physics.clear()
                    assert(not GameObject.bodyId(controller) and not GameObject.bodyId(visual))
                    Renderer.PurgeDrawBuffer()
                    GameObject.setVisible(visual,true)
                    assert(Renderer.RemoveRenderable(GameObject.renderable(visual)))
                    print("object lifecycle passed")
                    Input.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("object lifecycle passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("object lifecycle passed", self.run_command(output / "Test Scene.exe"))

    def test_simulation_and_collision_queries(self):
        (self.project / "Main.lua").write_text("""
            local scene = {}
            function scene.Start()
                local floor = Physics.addBody({shape="aabb", mass=0, scale={10,1,10},
                                               position={0,-0.5,0}, restitution=0.8})
                local ball = Physics.addBody({shape="sphere", position={0,2,0}, restitution=0.6})
                local bounced = false
                for i=1,120 do
                    Physics.step(1/120)
                    local p,v = Physics.bodyMotion(ball)
                    assert(p[2] > 0.44)
                    if Physics.hadContact(ball, floor) and v[2] > 1 then bounced = true end
                end
                assert(bounced)
                Physics.resetBody(ball, {0,3,0})
                local p,v = Physics.bodyMotion(ball)
                assert(p[2] == 3 and v[2] == 0)
                assert(Physics.removeBody(ball) and not Physics.removeBody(ball))
                assert(not pcall(Physics.bodyMotion, ball))
                assert(not pcall(Physics.setVelocity, floor, {1,0,0}))
                assert(not pcall(Physics.step, -1))
                local point = {shape="sphere", radius=0, position={0.5,0,0}}
                assert(Physics.overlaps(point, {shape="aabb"}))
                assert(not pcall(Physics.addBody, point))
                local player = Physics.addBody({shape="capsule", start={0,-0.3,0}, finish={0,0.3,0},
                                                position={-2,2,0}, gravityFactor=0})
                local wall = Physics.addBody({shape="obb", mass=0, position={0,2,0}, rotation={0,0,90}})
                Physics.setVelocity(player, {4,0,0})
                Physics.step(0.5)
                local pos = Physics.bodyMotion(player)
                assert(pos[1] < -0.95 and math.abs(pos[2]-2) < 0.01)
                assert(Physics.removeBody(wall))
                for axis, key in ipairs({"lockRotationX", "lockRotationY", "lockRotationZ"}) do
                    local spin = Physics.addBody({shape="obb", position={0,5,0}, gravityFactor=0,
                                                  [key]=true, angularVelocity={2,2,2}})
                    Physics.step(0.1)
                    local _,_,q,w = Physics.bodyMotion(spin)
                    assert(w[axis] == 0 and w[axis % 3 + 1] > 1 and q[1] < 0.999)
                    Physics.resetBody(spin, {0,5,0})
                    _,_,q,w = Physics.bodyMotion(spin)
                    assert(q[1] == 1 and w[1] == 0 and w[2] == 0 and w[3] == 0)
                    Physics.setAngularVelocity(spin, {3,3,3})
                    _,_,q,w = Physics.bodyMotion(spin)
                    assert(w[axis] == 0)
                    Physics.removeBody(spin)
                end
                local slider = Physics.addBody({shape="aabb", position={0,0.5,0}, velocity={2,0,0}, friction=0})
                Physics.step(0.25)
                local _,v = Physics.bodyMotion(slider)
                assert(v[1] > 1.99)
                assert(not pcall(Physics.setFriction, slider, -1))
                Physics.setFriction(slider, 1)
                Physics.step(0.5)
                _,v = Physics.bodyMotion(slider)
                assert(math.abs(v[1]) < 0.1)
                print("simulation passed")
                Input.close()
            end
            return {window={flags=WindowFlags.Hidden},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("simulation passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("simulation passed", self.run_command(output / "Test Scene.exe"))
        self.assertTrue((output / "Licenses/Jolt.txt").exists())

    def test_draw_buffer_automatic_shadows(self):
        entry = self.project / "Main.lua"
        script = """
            local scene = {}
            local caster, receiver, sun, point, spot
            local frame = 0
            function scene.Start()
                assert(not pcall(Renderer.setShadowBounds, {minimum={11,0,0}}))
                assert(not pcall(Renderer.setShadowBounds, {resolution=0}))
                Renderer.setShadowBounds({resolution=1073741824})
                sun = Renderer.addLight({type="directional"})
                point = Renderer.addLight({type="point", position={0, 0, 3}, shadowStrength=0.6})
                spot = Renderer.addLight({type="spot", position={0, 0, 3}, shadowFilterRadius=2})
                assert(not pcall(Renderer.prepareShadows, {}))
                assert(not pcall(Renderer.editLight, point, {shadowStrength=2}))
                assert(not pcall(Renderer.editLight, point, {shadowBias=-1}))
                assert(not pcall(Renderer.editLight, spot, {shadowFilterRadius=3}))
                caster = Renderer.create("cube", {castShadows=false, receiveShadows=false})
                receiver = Renderer.create("cube", {castShadows=false, receiveShadows=false})
                assert(Renderer.RegisterRenderable(caster))
                assert(Renderer.RegisterRenderable(receiver))
            end
            function scene.Update()
                frame = frame + 1
                Renderer.camera({position={0,0,5}})
                if frame == 2 then
                    -- A caster without any receivers needs no map.
                    Renderer.updateMaterial(caster, {castShadows=true})
                elseif frame == 3 then
                    Renderer.setShadowBounds({resolution=64})
                    Renderer.updateMaterial(receiver, {receiveShadows=true})
                    Renderer.updateTransform(caster, {position={0,0,0.75}})
                elseif frame == 4 then
                    Renderer.editLight(sun, {castShadows=false})
                    Renderer.editLight(point, {receiveShadows=false})
                    Renderer.editLight(spot, {shadowStrength=0})
                    -- No participating lights. Neither preparation path should allocate.
                    Renderer.setShadowBounds({resolution=1073741824})
                    assert(not pcall(Renderer.prepareShadows, {-1}))
                    Renderer.prepareShadows({caster})
                elseif frame == 5 then
                    Renderer.setShadowBounds({resolution=64})
                    Renderer.editLight(point, {receiveShadows=true, shadowBias=0.00001})
                    Renderer.editLight(spot, {shadowStrength=1, outer=90})
                    Renderer.prepareShadows({caster})
                    Renderer.draw(receiver)
                    %s
                elseif frame == 6 then
                    print("automatic shadows finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """
        entry.write_text(script % "", encoding="utf-8")
        self.assertIn("automatic shadows finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("automatic shadows finished", self.run_command(output / "Test Scene.exe"))

        # Restore the oversized map while both flags are in use to prove that
        # present actually requests a depth pass with the configured settings.
        entry.write_text(script % "Renderer.setShadowBounds({resolution=1073741824})", encoding="utf-8")
        result = subprocess.run([LUA, self.project], cwd=self.root, text=True,
                                capture_output=True, timeout=18)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Shadow resolution exceeds supported texture dimensions", result.stderr)
