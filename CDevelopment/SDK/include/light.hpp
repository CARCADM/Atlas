#pragma once

#include "atlas_export.hpp"

#include "transform.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

/** @brief Select how a light reaches surfaces. */
enum class LightType { Directional = 0, Point = 1, Spot = 2 };

/** @brief Editable light in world space. Rotation aims directional and spot lights along local -Z. */
struct Light {
    LightType type = LightType::Directional;
    /** @brief Position for point and spot lights, rotation for directional and spot lights. Scale is ignored. */
    Transform transform;
    /** @brief Finite, nonnegative RGB light color. */
    glm::vec3 color{1.0f};
    /** @brief Finite, nonnegative brightness multiplier. */
    float intensity = 1.0f;
    /** @brief Positive distance in scene units where a point or spot light fades to zero. */
    float range = 10.0f;
    /** @brief Spot half angles in degrees. Use 0 <= inner < outer <= 90. */
    float innerAngleDegrees = 20.0f;
    float outerAngleDegrees = 30.0f;
};

/** @brief Own the lights for one scene. Pass the same collection to each draw that shares its lighting. */
class SceneLighting {
public:
    using LightId = std::uint64_t;
    static constexpr std::size_t maxLights = 16;

    /** @brief Finite, nonnegative ambient RGB shared by the scene. */
    glm::vec3 ambientColor{0.2f};

    /** @brief Add a copy of the light. Returns a scene-local ID. Throws std::length_error at capacity. */
    ATLAS_API LightId addLight(const Light& light);
    /** @brief Remove by ID. Returns false if the ID does not exist in this scene. */
    ATLAS_API bool removeLight(LightId id);
    /** @brief Edit an owned light. Throws std::out_of_range for a missing ID.
     *  Adding or removing lights can invalidate references. Use the ID to look the light up again. */
    ATLAS_API Light& light(LightId id);
    ATLAS_API const Light& light(LightId id) const;
    [[nodiscard]] std::size_t size() const noexcept { return lights_.size(); }

private:
    friend class Renderer;
    struct Entry {
        LightId id;
        Light light;
    };

    std::vector<Entry> lights_;
    LightId nextId_ = 1;
};
