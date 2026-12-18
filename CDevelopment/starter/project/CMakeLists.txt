cmake_minimum_required(VERSION 3.20)
project(Game LANGUAGES CXX)

find_package(AtlasEngine CONFIG REQUIRED)

add_executable(Game main.cpp)
target_link_libraries(Game PRIVATE Atlas::AtlasEngine)
target_include_directories(Game PRIVATE include)
target_compile_definitions(Game PRIVATE ATLAS_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
set_target_properties(Game PROPERTIES CXX_EXTENSIONS OFF)

# Keep the DLL next to the executable even after an SDK-only update.
add_custom_target(CopyAtlasRuntime
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Atlas::AtlasEngine>" "${CMAKE_CURRENT_BINARY_DIR}"
    VERBATIM
)
add_dependencies(Game CopyAtlasRuntime)
