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
        self.assertEqual(tables, ["Core", "Engine", "EventBus", "Input", "Math", "Physics", "Renderer", "Window"])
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

    def test_bindings_in_source_and_packaged_game(self):
        (self.project / "assets/face.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x80\x00")
        (self.project / "Main.lua").write_text("""
            local scene = {}
            local frame, window, mesh = 0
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
                Renderer.uvRegion(mesh,{0.25,0},{0.5,1})
                local faces = {}
                for _, name in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                    faces[name] = "face.ppm"
                end
                local cube = Renderer.create("cube",{cubemap=faces})
                local width, height, levels = Renderer.textureSize(cube,"cubemap")
                assert(width == 1 and height == 1 and levels == 1 and Renderer.textureSize(cube) == nil)
                Renderer.destroy(cube)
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
                Renderer.draw(mesh,{quaternion=rotation})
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
