#include "AtlasLib.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <exception>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <optional>
#include <thread>
#include <vector>

// Mouse look and movement are playground behavior, independent of the renderer.
struct FlyCamera {
    Viewer viewer;
    static constexpr float lookSensitivity = 0.15f;
    float pitch = -9.0f;
    float yaw = 0.0f;
    float moveSpeed = 3.0f;
    bool looking = false;

    Vector update(Window& window)
    {
        const auto windowId = window.id();
        const bool rightHeld = Input::GetPressed(KeyCode::MouseRight, windowId);
        if (rightHeld != looking) {
            window.setRelativeMouseMode(rightHeld);
            looking = rightHeld;
        } else if (looking) {
            const Vector2 mouse = Input::GetMouseDelta(windowId);
            yaw -= mouse.x * lookSensitivity;
            pitch = std::clamp(pitch - mouse.y * lookSensitivity, -89.0f, 89.0f);
            viewer.transform.rotation = Math::fromEulerDegrees({pitch, yaw, 0.0f});
        }

        const int scroll = Input::GetMouseScroll(windowId);
        if (scroll > 0) moveSpeed = std::min(moveSpeed * 1.25f, 30.0f);
        if (scroll < 0) moveSpeed = std::max(moveSpeed / 1.25f, 0.25f);

        // Move in camera space, including pitch, with equal speed on diagonals.
        const auto held = [windowId](KeyCode key) {
            return Input::GetPressed(key, windowId) ? 1.0f : 0.0f;
        };
        const Vector movement{held(KeyCode::D) - held(KeyCode::A), 0.0f,
                              held(KeyCode::S) - held(KeyCode::W)};
        if (Math::dot(movement, movement) > 0.0f) {
            const auto direction = Math::rotate(Math::normalize(movement), viewer.transform.rotation);
            return Math::multiply(direction, moveSpeed);
        }
        return {};
    }
};

PhysicsObject staticBox(Vector position, Vector size, float restitution = 0.0f)
{
    PhysicsObject box(Collision{Collisions::AABB{Vector(-0.5f), Vector(0.5f)}}, 0.0f, restitution);
    box.transform.position = position;
    box.transform.scale = size;
    return box;
}

bool resolveContact(PhysicsObject& moving, const PhysicsObject& obstacle)
{
    const auto collision = moving.testCollision(obstacle);
    if (!collision) return false;
    moving.transform.position = Math::add(moving.transform.position, collision->first.positionCorrection);
    moving.velocity = Math::add(moving.velocity, collision->first.velocityChange);
    return true;
}

// Keep each player step shorter than the capsule radius for discrete collision checks.
bool movePlayer(PhysicsObject& player, const PhysicsObject& floor, const PhysicsObject& wall, float deltaSeconds)
{
    const float duration = std::min(deltaSeconds, 0.1f);
    constexpr float maxStepDistance = 0.12f;
    const int steps = std::max(1, static_cast<int>(std::ceil(Math::length(player.velocity) *
                                                            duration / maxStepDistance)));
    const float step = duration / static_cast<float>(steps);
    bool touchedWall = false;
    for (int i = 0; i < steps; ++i) {
        player.transform.position = Math::add(player.transform.position, Math::multiply(player.velocity, step));
        resolveContact(player, floor);
        if (resolveContact(player, wall)) touchedWall = true;
    }
    return touchedWall;
}

void dropCube(PhysicsObject& cube, const PhysicsObject& floor, float deltaSeconds)
{
    constexpr float gravity = 9.81f;
    const float duration = std::min(deltaSeconds, 0.1f);
    const int steps = std::max(1, static_cast<int>(std::ceil(duration * 120.0f)));
    const float step = duration / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        cube.velocity.y -= gravity * step;
        cube.transform.position.y += cube.velocity.y * step;
        resolveContact(cube, floor);
    }
}

// Declare the window first so the meshes are destroyed before it.
void runScene()
{
    Window mainWindow("AtlasEngine Playground | WASD: move | Space: drop cube | 1/2/3: lights",
                      960, 640, WindowFlags::Resizable);
    Core::setBackfaceCulling(true);

    FlyCamera camera;
    camera.viewer.transform.rotation = Math::fromEulerDegrees({camera.pitch, camera.yaw, 0.0f});
    camera.viewer.activate();

    const Vector eyeOffset{0.0f, 0.65f, 0.0f};
    PhysicsObject player(Collision{Collisions::Capsule{{0.0f, -0.45f, 0.0f}, {0.0f, 0.45f, 0.0f}, 0.28f}});
    player.transform.position = {0.0f, 0.73f, 7.0f};

    const auto floor = staticBox({0.0f, -0.15f, 0.0f}, {14.0f, 0.3f, 16.0f}, 0.65f);
    const auto wall = staticBox({0.0f, 0.85f, -0.65f}, {1.1f, 1.7f, 0.6f});
    auto floorMesh = Renderer::cube();
    floorMesh.transform = floor.transform;
    floorMesh.material.baseColor = {0.42f, 0.49f, 0.54f};
    auto wallMesh = Renderer::cube();
    wallMesh.transform = wall.transform;

    ShaderCompiler shaders;
    Material custom;
    custom.shader = shaders.registerShader("shaders/example.atlas");
    custom.baseColor = {0.9f, 0.12f, 0.16f};
    auto triangle = Renderer::triangle();
    triangle.material = custom;
    triangle.transform.position = {-3.35f, 2.18f, -1.4f};
    const auto triangleTilt = Math::fromEulerDegrees({0.0f, 0.0f, 15.0f});
    triangle.transform.rotation = triangleTilt;

    // One image demonstrates repeat sampling, textured lighting, and an unlit panel.
    const auto textTexture = Texture::load2D("TextTexture.jpg");
    floorMesh.material.texture2D.image = textTexture;
    floorMesh.material.texture2D.sampling.wrapU = TextureWrap::Repeat;
    floorMesh.material.texture2D.sampling.wrapV = TextureWrap::Repeat;
    floorMesh.uvRegion.scale = {7.0f, 8.0f};
    const float textureAspect = static_cast<float>(textTexture.width()) / textTexture.height();
    const float textWidth = std::min(1.55f, 1.2f * textureAspect);
    auto rectangle = Renderer::rectangle(textWidth, textWidth / textureAspect);
    rectangle.transform.position = {3.15f, 2.18f, -1.4f};
    rectangle.material.texture2D.image = textTexture;

    constexpr float cubeSize = 0.85f;
    const Vector dropPosition{-1.85f, 2.4f, 0.3f};
    PhysicsObject fallingCube(Collision{Collisions::AABB{Vector(-cubeSize / 2), Vector(cubeSize / 2)}},
                              1.0f, 0.65f);
    fallingCube.transform.position = dropPosition;
    auto cubeMesh = Renderer::cube(cubeSize);
    cubeMesh.material.texture2D.image = textTexture;

    auto prism = Renderer::prism(0.63f, 0.8f, 5);
    prism.transform.position = {1.9f, 0.84f, 0.0f};
    prism.transform.rotation = Math::fromEulerDegrees({12.0f, -30.0f, 0.0f});
    prism.material.baseColor = {0.32f, 0.29f, 0.85f};
    prism.material.shininess = 20.0f;

    SceneLighting sceneLights;
    sceneLights.ambientColor = {0.45f, 0.45f, 0.45f};

    Light sun{LightType::Directional};
    sun.transform.rotation = Math::fromEulerDegrees({-36.0f, 22.0f, 0.0f});
    sun.intensity = 0.85f;

    Light point{LightType::Point};
    point.transform.position = {2.15f, 1.55f, 1.1f};
    point.color = {0.32f, 0.62f, 1.0f};
    point.intensity = 1.8f;
    point.range = 4.0f;
    point.shadowStrength = 0.8f;

    Light spot{LightType::Spot};
    spot.transform.position = {-1.85f, 2.5f, 2.4f};
    spot.transform.rotation = Math::fromEulerDegrees({-35.0f, 0.0f, 0.0f});
    spot.color = {1.0f, 0.65f, 0.35f};
    spot.intensity = 2.0f;
    spot.range = 5.0f;
    spot.innerAngleDegrees = 14.0f;
    spot.outerAngleDegrees = 26.0f;
    spot.shadowFilterRadius = 2;

    const std::array demoLights{sun, point, spot};
    constexpr std::array lightKeys{KeyCode::Digit1, KeyCode::Digit2, KeyCode::Digit3};
    std::array<std::optional<SceneLighting::LightId>, demoLights.size()> lightIds;
    for (std::size_t i = 0; i < demoLights.size(); ++i)
        lightIds[i] = sceneLights.addLight(demoLights[i]);
    sceneLights.shadowBounds = {{-7, -0.3f, -8}, {7, 3.5f, 8}};
    Renderer::setDrawBufferScene(&sceneLights);
    floorMesh.material.castShadows = false;
    prism.material.castShadows = false;
    for (const Renderer* mesh : {&floorMesh, &cubeMesh, &prism, &wallMesh})
        Renderer::RegisterRenderable(*mesh);

    bool flipped = false;
    bool useCustomMaterial = true;
    while (EventBus::PollEvents()) {
        if (Input::GetDown(KeyCode::Escape)) {
            mainWindow.close();
            break;
        }
        const float deltaSeconds = Engine::GetDeltaTimeF();
        player.velocity = camera.update(mainWindow);
        const bool touchedWall = movePlayer(player, floor, wall, deltaSeconds);
        camera.viewer.transform.position = Math::add(player.transform.position, eyeOffset);
        wallMesh.material.baseColor = touchedWall ? glm::vec3(1.0f, 0.53f, 0.13f) :
                                                   glm::vec3(0.13f, 0.50f, 0.43f);

        for (std::size_t i = 0; i < lightKeys.size(); ++i) {
            if (!Input::GetDown(lightKeys[i])) continue;
            if (lightIds[i]) {
                sceneLights.removeLight(*lightIds[i]);
                lightIds[i].reset();
            } else {
                lightIds[i] = sceneLights.addLight(demoLights[i]);
            }
        }

        if (Input::GetDown(KeyCode::C)) {
            const bool enabled = !Core::graphicsSettings().backfaceCulling;
            Core::setBackfaceCulling(enabled);
            std::cout << "Backface culling " << (enabled ? "on" : "off") << '\n';
        }
        if (Input::GetDown(KeyCode::F)) {
            // Turn both meshes around without changing their positions or UVs.
            flipped = !flipped;
            const auto flip = Math::fromEulerDegrees({0.0f, flipped ? 180.0f : 0.0f, 0.0f});
            rectangle.transform.rotation = flip;
            triangle.transform.rotation = Math::compose(triangleTilt, flip);
        }

        const auto turn = Math::fromEulerDegrees({0.0f, 25.0f * deltaSeconds, 0.0f});
        prism.transform.rotation = Math::compose(turn, prism.transform.rotation);
        if (Input::GetPressed(KeyCode::Left)) triangle.transform.position.x -= deltaSeconds;
        if (Input::GetPressed(KeyCode::Right)) triangle.transform.position.x += deltaSeconds;
        if (Input::GetDown(KeyCode::Space)) {
            fallingCube.transform.position = dropPosition;
            fallingCube.velocity = {};
        }
        dropCube(fallingCube, floor, deltaSeconds);
        cubeMesh.transform = fallingCube.transform;
        if (Input::GetDown(KeyCode::M)) {
            useCustomMaterial = !useCustomMaterial;
            if (useCustomMaterial) triangle.material = custom;
            else triangle.resetMaterial();
        }

        if (mainWindow.beginFrame({0.075f, 0.115f, 0.17f, 1.0f})) {
            const auto size = mainWindow.pixelSize();
            camera.viewer.projection = glm::perspective(Math::radians(45.0f),
                Viewport::aspectRatio(size.x, size.y), 0.1f, 100.0f);
            triangle.draw();
            rectangle.draw();
            mainWindow.present();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

int main(int, char**)
{
    try {
        Assets::setRoot(PLAYGROUND_ASSET_DIR);
        runScene();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
