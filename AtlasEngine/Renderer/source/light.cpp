#include "light.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

SceneLighting::LightId SceneLighting::addLight(const Light& light)
{
    if (lights_.size() == maxLights)
        throw std::length_error("Scene lighting supports up to " + std::to_string(maxLights) + " lights");
    if (nextId_ == 0)
        throw std::overflow_error("Scene light IDs are exhausted");
    lights_.push_back({nextId_, light});
    return nextId_++;
}

bool SceneLighting::removeLight(LightId id)
{
    const auto entry = std::find_if(lights_.begin(), lights_.end(),
                                    [id](const Entry& light) { return light.id == id; });
    if (entry == lights_.end()) return false;
    lights_.erase(entry);
    return true;
}

Light& SceneLighting::light(LightId id)
{
    for (auto& entry : lights_) {
        if (entry.id == id) return entry.light;
    }
    throw std::out_of_range("No light with that ID in this scene");
}

const Light& SceneLighting::light(LightId id) const
{
    for (const auto& entry : lights_) {
        if (entry.id == id) return entry.light;
    }
    throw std::out_of_range("No light with that ID in this scene");
}
