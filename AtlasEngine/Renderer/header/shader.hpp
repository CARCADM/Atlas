#pragma once

#include "atlas_export.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

/** @brief Copyable managed shader; no native handle is exposed. Last owner must die before the last Window. */
class Shader {
public:
    /** @brief Empty shader selects a renderer's built-in fallback. */
    Shader() = default;
    /** @brief Compile a graphics or compute asset. Use ShaderCompiler for caching across loads. */
    static ATLAS_API Shader load(const std::string& filename);
    /** @brief True for a compute-only program. */
    [[nodiscard]] ATLAS_API bool isCompute() const noexcept;
    /** @brief True when a graphics program includes a triangle-input geometry stage. */
    [[nodiscard]] ATLAS_API bool hasGeometry() const noexcept;
    /** @brief Dispatch workgroups with a read/write float array at SSBO binding 1.
     *  Returns the synchronized result. Requires a current window on the main thread. */
    [[nodiscard]] ATLAS_API std::vector<float> dispatch(const std::vector<float>& data, unsigned groupsX = 1,
                                                        unsigned groupsY = 1, unsigned groupsZ = 1) const;
    /** @brief Whether this object references a compiled program. */
    bool valid() const noexcept { return static_cast<bool>(state_); }
private:
    struct State;
    std::shared_ptr<State> state_;
    explicit Shader(std::shared_ptr<State> state) : state_(std::move(state)) {}
    friend class ShaderCompiler;
    friend class Renderer;
    friend class DirectionalShadowMap;
};

/** @brief Load .atlas shaders relative to the asset root. Requires a current Window context. */
class ShaderCompiler {
public:
    /** @brief Register/cache an asset-relative path. Errors include filename, stage, and driver log where applicable. */
    ATLAS_API Shader registerShader(const std::string& filename);
    /** @brief Shared built-in unlit 2D shader. */
    static ATLAS_API Shader builtin2D();
    /** @brief Shared metallic-roughness PBR shader for directional, point and spot lighting. */
    static ATLAS_API Shader builtin3D();
private:
    friend class DirectionalShadowMap;
    static Shader compile(const std::string& vertex, const std::string& fragment, const std::string& label,
                          const std::string& geometry = {}, const std::string& compute = {});
    std::unordered_map<std::string, Shader> shaders_;
};
