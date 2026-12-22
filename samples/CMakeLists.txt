add_library(sentinel_patrol STATIC patrol.cpp patrol.hpp)
target_include_directories(sentinel_patrol PUBLIC .)
target_link_libraries(sentinel_patrol PUBLIC Sentinel::Core)
sentinel_defaults(sentinel_patrol)

add_library(sentinel_relay STATIC relay/game.cpp relay/guards.cpp relay/game.hpp
    relay/director.cpp relay/director.hpp relay/partner.cpp relay/partner.hpp relay/traffic.cpp relay/traffic.hpp)
target_include_directories(sentinel_relay PUBLIC .)
target_link_libraries(sentinel_relay PUBLIC Sentinel::AI Sentinel::Script)
sentinel_defaults(sentinel_relay)

add_library(sentinel_dialogue STATIC npc/dialogue.cpp npc/dialogue.hpp npc/memory.cpp)
target_link_libraries(sentinel_dialogue PUBLIC sentinel_relay)
target_include_directories(sentinel_dialogue SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/json")
target_compile_definitions(sentinel_dialogue PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(sentinel_dialogue PRIVATE /bigobj)
endif()
sentinel_defaults(sentinel_dialogue)

add_library(sentinel_editor_model STATIC
    editor/document.hpp editor/document.cpp editor/storage.cpp)
target_link_libraries(sentinel_editor_model PUBLIC sentinel_relay)
target_include_directories(sentinel_editor_model SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/json")
target_compile_definitions(sentinel_editor_model PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(sentinel_editor_model PRIVATE /bigobj)
endif()
sentinel_defaults(sentinel_editor_model)

add_library(sentinel_campaign STATIC front/battle.cpp front/battle.hpp front/levels.cpp front/field.cpp front/field.hpp
    front/tactics/director.cpp front/tactics/director.hpp front/tactics/sensors.cpp)
target_link_libraries(sentinel_campaign PUBLIC Sentinel::AI Sentinel::Model)
target_include_directories(sentinel_campaign PUBLIC .)
target_include_directories(sentinel_campaign SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/json")
target_compile_definitions(sentinel_campaign PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(sentinel_campaign PRIVATE /bigobj)
endif()
sentinel_defaults(sentinel_campaign)

add_library(sentinel_tactics SHARED front/tactics/bridge.cpp front/tactics/bridge.h)
target_link_libraries(sentinel_tactics PRIVATE sentinel_campaign)
set_target_properties(sentinel_tactics PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
sentinel_defaults(sentinel_tactics)

add_library(sentinel_duo STATIC front/duo/raid.cpp front/duo/protocol.cpp front/duo/session.cpp front/duo/trace.cpp)
target_link_libraries(sentinel_duo PUBLIC sentinel_campaign Sentinel::Net)
sentinel_defaults(sentinel_duo)

add_executable(SentinelServer front/duo/server.cpp)
target_link_libraries(SentinelServer PRIVATE sentinel_duo)
sentinel_defaults(SentinelServer)

add_library(sentinel_duel STATIC front/league/duel.cpp front/league/duel.hpp
    front/league/match.cpp front/league/match.hpp front/league/lab.cpp front/league/lab.hpp)
target_include_directories(sentinel_duel PUBLIC . "${PROJECT_SOURCE_DIR}/engine/include")
target_compile_features(sentinel_duel PUBLIC cxx_std_20)
set_target_properties(sentinel_duel PROPERTIES POSITION_INDEPENDENT_CODE ON)
sentinel_defaults(sentinel_duel)

add_library(sentinel_arena SHARED front/league/bridge.cpp front/league/bridge.h)
target_link_libraries(sentinel_arena PRIVATE sentinel_duel)
set_target_properties(sentinel_arena PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
sentinel_defaults(sentinel_arena)

add_executable(SentinelAI relay/ai_cli.cpp relay/script_cli.cpp front/tactics/cli.cpp)
target_link_libraries(SentinelAI PRIVATE sentinel_dialogue sentinel_editor_model sentinel_campaign)
sentinel_defaults(SentinelAI)
# Keep the same input map beside the GUI and the portable executable.
add_custom_target(relay_assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${PROJECT_SOURCE_DIR}/assets/relay07"
        "$<TARGET_FILE_DIR:SentinelAI>/assets/relay07"
    VERBATIM)
add_dependencies(SentinelAI relay_assets)
add_executable(SentinelArena front/league/cli.cpp)
target_link_libraries(SentinelArena PRIVATE sentinel_duel)
add_dependencies(SentinelArena relay_assets sentinel_arena)
sentinel_defaults(SentinelArena)

if(WIN32 AND SENTINEL_BUILD_GL)
    add_library(sentinel_radio STATIC npc/panel.cpp npc/panel.hpp)
    target_link_libraries(sentinel_radio PUBLIC sentinel_dialogue sentinel_imgui)
    sentinel_defaults(sentinel_radio)
    add_library(sentinel_png STATIC relay/png.c)
    target_link_libraries(sentinel_png PRIVATE sentinel_glad)
    add_executable(SentinelFront WIN32 front/main.cpp front/presentation.cpp front/rig.cpp front/bench.cpp
        front/presentation.hpp front/console.hpp front/console.cpp front/coop_ui.cpp front/league_ui.cpp
        front/tactics_ui.cpp)
    target_compile_definitions(SentinelFront PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(SentinelFront PRIVATE sentinel_duo sentinel_duel Sentinel::Renderer
        sentinel_imgui sentinel_png sentinel_glad glfw shell32 gdi32)
    sentinel_defaults(SentinelFront)
    add_dependencies(SentinelFront relay_assets)
    add_library(sentinel_world_view STATIC relay/resources.cpp relay/resources.hpp relay/stage.cpp relay/stage.hpp)
    target_link_libraries(sentinel_world_view PUBLIC sentinel_relay Sentinel::Renderer)
    sentinel_defaults(sentinel_world_view)
    add_executable(SentinelRelay WIN32
        relay/main.cpp relay/hud.cpp relay/hud.hpp relay/radio.cpp relay/radio.hpp)
    target_compile_definitions(SentinelRelay PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(SentinelRelay PRIVATE sentinel_world_view sentinel_editor_model
        sentinel_radio sentinel_png glfw sentinel_glad shell32 gdi32)
    sentinel_defaults(SentinelRelay)
    add_dependencies(SentinelRelay relay_assets)
    add_executable(SentinelEditor WIN32
        editor/main.cpp editor/editor.cpp editor/editor.hpp editor/theme.cpp
        editor/viewport.cpp editor/panels.cpp editor/graph.cpp
        editor/traffic_lab.hpp editor/traffic_lab.cpp editor/script_lab.hpp editor/script_lab.cpp)
    target_compile_definitions(SentinelEditor PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN GLFW_EXPOSE_NATIVE_WIN32)
    target_link_libraries(SentinelEditor PRIVATE sentinel_world_view sentinel_editor_model
        sentinel_radio sentinel_png sentinel_glad shell32 comdlg32 gdi32)
    sentinel_defaults(SentinelEditor)
    add_dependencies(SentinelEditor relay_assets)
endif()

add_executable(SentinelCLI cli.cpp benchmark.cpp benchmark.hpp)
target_link_libraries(SentinelCLI PRIVATE sentinel_patrol)
sentinel_defaults(SentinelCLI)

if(WIN32 AND SENTINEL_BUILD_LAB)
    add_executable(SentinelLab WIN32 win32/main.cpp win32/canvas.cpp win32/map.cpp
                   win32/lab.hpp win32/drawing.hpp)
    target_compile_definitions(SentinelLab PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(SentinelLab PRIVATE sentinel_patrol gdiplus shell32 ole32)
    sentinel_defaults(SentinelLab)
endif()
