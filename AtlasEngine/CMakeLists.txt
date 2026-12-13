cmake_minimum_required(VERSION 3.16)
project(AtlasEngine LANGUAGES C CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(OpenGL REQUIRED)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(_dependencies/SDL EXCLUDE_FROM_ALL)

set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(_dependencies/glm EXCLUDE_FROM_ALL)

add_library(glad STATIC _dependencies/glad/src/gl.c)
target_include_directories(glad PUBLIC _dependencies/glad/include)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ATLAS_DEPENDENCIES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/_dependencies")

add_subdirectory(Engine)
add_subdirectory(Renderer)
add_subdirectory(Physics)

add_library(AtlasEngine SHARED)
target_link_libraries(AtlasEngine PRIVATE Atlas::Engine Atlas::Renderer Atlas::Physics)
target_compile_features(AtlasEngine PUBLIC cxx_std_17)
target_include_directories(AtlasEngine PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Engine/header>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Renderer/header>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Physics/header>"
    "$<BUILD_INTERFACE:${ATLAS_DEPENDENCIES_DIR}/glm>"
    "$<INSTALL_INTERFACE:include>"
)
set_target_properties(AtlasEngine PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

install(TARGETS AtlasEngine EXPORT AtlasEngineTargets
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)
install(DIRECTORY include/ Engine/header/ Renderer/header/ Physics/header/
    DESTINATION include FILES_MATCHING PATTERN "*.hpp" PATTERN "windowpresentation.hpp" EXCLUDE
)
install(DIRECTORY _dependencies/glm/glm DESTINATION include
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.inl" PATTERN "*.h"
)
install(FILES _dependencies/glm/copying.txt DESTINATION share/AtlasEngine/licenses RENAME GLM.txt)
install(FILES _dependencies/SDL/LICENSE.txt DESTINATION share/AtlasEngine/licenses RENAME SDL.txt)
install(EXPORT AtlasEngineTargets NAMESPACE Atlas:: FILE AtlasEngineConfig.cmake
    DESTINATION lib/cmake/AtlasEngine
)
