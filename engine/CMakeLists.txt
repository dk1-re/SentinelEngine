add_library(sentinel_core STATIC
    src/registry.cpp
    src/scene.cpp
    src/job_pool.cpp
    src/space.cpp
    src/store.cpp
    include/sentinel/physics/space.hpp
    include/sentinel/assets/store.hpp
    include/sentinel/core/batch_queue.hpp
    include/sentinel/core/event_bus.hpp
    include/sentinel/core/fixed_clock.hpp
    include/sentinel/core/frame_arena.hpp
    include/sentinel/core/job_pool.hpp
    include/sentinel/ecs/command_buffer.hpp
    include/sentinel/ecs/entity.hpp
    include/sentinel/ecs/registry.hpp
    include/sentinel/runtime/scene.hpp
)
add_library(Sentinel::Core ALIAS sentinel_core)
target_include_directories(sentinel_core PUBLIC include)
target_compile_features(sentinel_core PUBLIC cxx_std_20)
target_link_libraries(sentinel_core PUBLIC Threads::Threads)
sentinel_defaults(sentinel_core)

add_library(sentinel_net STATIC src/datagram.cpp include/sentinel/net/datagram.hpp)
add_library(Sentinel::Net ALIAS sentinel_net)
target_link_libraries(sentinel_net PUBLIC Sentinel::Core)
if(WIN32)
    target_link_libraries(sentinel_net PRIVATE ws2_32)
    target_compile_definitions(sentinel_net PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
sentinel_defaults(sentinel_net)

add_library(sentinel_script STATIC src/program.cpp include/sentinel/script/program.hpp)
add_library(Sentinel::Script ALIAS sentinel_script)
target_link_libraries(sentinel_script PUBLIC Sentinel::Core PRIVATE sentinel_lua)
sentinel_defaults(sentinel_script)

add_library(sentinel_ai STATIC
    include/sentinel/ai/behavior.hpp
    include/sentinel/ai/planner.hpp
    include/sentinel/ai/inference.hpp
    src/ai/inference.cpp
    include/sentinel/ai/navigation.hpp
    include/sentinel/ai/flow.hpp
    include/sentinel/ai/crowd.hpp
    include/sentinel/ai/perception.hpp
    include/sentinel/ai/squad.hpp
    src/ai/navigation.cpp
    src/ai/flow.cpp
    src/ai/crowd.cpp
    src/ai/perception.cpp
    src/ai/squad.cpp
)
add_library(Sentinel::AI ALIAS sentinel_ai)
target_link_libraries(sentinel_ai PUBLIC Sentinel::Core)
target_compile_definitions(sentinel_ai PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
sentinel_defaults(sentinel_ai)

add_library(sentinel_model STATIC src/model.cpp include/sentinel/assets/model.hpp)
add_library(Sentinel::Model ALIAS sentinel_model)
target_link_libraries(sentinel_model PUBLIC Sentinel::Core sentinel_math)
target_include_directories(sentinel_model SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/json")
if(MSVC)
    target_compile_options(sentinel_model PRIVATE /bigobj)
endif()
sentinel_defaults(sentinel_model)

if(SENTINEL_BUILD_GL)
    add_library(sentinel_renderer STATIC
        include/sentinel/render/gl.hpp
        src/gl/program.hpp
        src/gl/mesh.hpp
        src/gl/mesh.cpp
        src/gl/renderer.cpp
    )
    add_library(Sentinel::Renderer ALIAS sentinel_renderer)
    target_link_libraries(sentinel_renderer PUBLIC Sentinel::Core sentinel_math PRIVATE sentinel_glad)
    sentinel_defaults(sentinel_renderer)
endif()
