#include "AtlasLib.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <vector>

int main()
{
    try {
        Window window("Directional shadow verification", 320, 240, WindowFlags::None);
        auto floor = Renderer::cube();
        floor.transform.position = {0, -0.1f, 0};
        floor.transform.scale = {8, 0.2f, 8};
        floor.material.specularColor = {0, 0, 0};
        auto caster = Renderer::cube();
        caster.transform.position = {-1.5f, 1.0f, 0};
        SceneLighting scene;
        Light sun{LightType::Directional};
        sun.transform.rotation = Math::fromEulerDegrees({-90, 0, 0});
        sun.color = {0.5f, 0, 0};
        auto sunId = scene.addLight(sun);
        Light point{LightType::Point};
        point.transform.position = {-1.5f, 2, 0};
        point.color = {0, 0.8f, 0};
        point.range = 5;
        scene.addLight(point);
        DirectionalShadowMap map;
        const DirectionalShadowBounds bounds{{-4, -1, -4}, {4, 3, 4}};
        const std::vector<const Renderer*> casters{&caster};
        const glm::vec3 eye{0, 8, 0};
        const auto camera = glm::ortho(-4.0f, 4.0f, -3.0f, 3.0f, 0.1f, 15.0f) *
                            glm::lookAt(eye, glm::vec3(0), glm::vec3(0, 0, -1));
        const auto size = window.pixelSize();
        auto sample = [&](int x) {
            std::array<GLubyte, 4> color{};
            glReadPixels(x * size.x / 16, size.y / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
            std::cout << static_cast<int>(color[0]) << "," << static_cast<int>(color[1])
                      << "," << static_cast<int>(color[2]) << " ";
            return color;
        };
        if (!window.beginFrame()) throw std::runtime_error("Framebuffer unavailable");
        floor.draw(scene, camera, eye);
        const auto lightLeft = sample(5);
        const auto lightRight = sample(11);
        if (!window.beginFrame()) throw std::runtime_error("Framebuffer unavailable");
        map.prepare(scene, sunId, bounds, casters, 512);
        floor.draw(scene, map, camera, eye);
        const auto shadowLeft = sample(5);
        const auto clearRight = sample(11);
        if (!window.beginFrame()) throw std::runtime_error("Framebuffer unavailable");
        caster.transform.position.x = 1.5f;
        map.prepare(scene, sunId, bounds, casters, 512);
        floor.draw(scene, map, camera, eye);
        const auto clearLeft = sample(5);
        const auto shadowRight = sample(11);
        std::cout << "\n";
        if (glGetError() != GL_NO_ERROR || lightLeft[0] < 90 || shadowLeft[0] >= lightLeft[0] / 2 ||
            clearRight != lightRight || clearLeft != lightLeft || shadowRight[0] >= lightRight[0] / 2 ||
            shadowLeft[1] != lightLeft[1] || shadowRight[1] != lightRight[1] ||
            shadowLeft[2] != lightLeft[2] || shadowRight[2] != lightRight[2])
            throw std::runtime_error("Expected moving red-light shadow with unchanged green and ambient");
        std::cout << "Verified shadow motion, selective attenuation, ambient and viewport restoration.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
