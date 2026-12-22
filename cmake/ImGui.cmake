include(FetchContent)
FetchContent_Declare(imgui
    URL "${PROJECT_SOURCE_DIR}/third_party/imgui-1.91.9b-docking.tar.gz"
    URL_HASH SHA256=466fdef9b18de15f0bb6e288e3d00ffa3d82200ec458ce5e4f724a161d9528a5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR sentinel-source-only
)
FetchContent_MakeAvailable(imgui)
add_library(sentinel_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp")
target_include_directories(sentinel_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_link_libraries(sentinel_imgui PUBLIC glfw)
target_compile_definitions(sentinel_imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS PRIVATE GLFW_INCLUDE_NONE)
target_compile_features(sentinel_imgui PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(sentinel_imgui PRIVATE /utf-8 /bigobj)
endif()
