#pragma once

#include "atlas_export.hpp"

#include <filesystem>
#include <string>

/** @brief Select the directory containing application assets. */
class Assets {
public:
    /** @brief Set the root for subsequent loads. Relative paths resolve against the current working directory. */
    static ATLAS_API void setRoot(const std::filesystem::path& directory);
    /** @brief Get the configured root. Defaults to assets/ in the working directory until explicitly set. */
    static ATLAS_API std::filesystem::path root();
    /** @brief Resolve a relative UTF-8 asset path. Throws if it escapes the configured directory. */
    static ATLAS_API std::filesystem::path resolve(const std::string& path);
};
