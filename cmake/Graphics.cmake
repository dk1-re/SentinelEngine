include(FetchContent)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw
    URL "${PROJECT_SOURCE_DIR}/third_party/glfw-3.4.tar.gz"
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)
FetchContent_MakeAvailable(glfw)
# GLFW's source archive ships a generated GL 3.3 loader used by its own examples.
add_library(sentinel_glad STATIC "${PROJECT_SOURCE_DIR}/engine/src/gl/loader.c")
target_include_directories(sentinel_glad SYSTEM PUBLIC "${glfw_SOURCE_DIR}/deps")
target_compile_definitions(sentinel_glad PUBLIC GLFW_INCLUDE_NONE)
