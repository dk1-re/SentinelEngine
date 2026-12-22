include(FetchContent)

# Pinned local source archive. No download or preinstalled GTest is required.
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
# GoogleTest's own Python tests are disabled. Avoid searching system PATH
# and the registry for an interpreter the engine never invokes.
set(CMAKE_DISABLE_FIND_PACKAGE_Python3 TRUE)
FetchContent_Declare(googletest
    URL "${PROJECT_SOURCE_DIR}/third_party/googletest-1.14.0.tar.gz"
    URL_HASH SHA256=8ad598c73ad796e0d8280b082cebd82a630d73e73cd3c70057938a6501bba5d7
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(googletest)

add_executable(sentinel_tests
    arena_tests.cpp
    space_tests.cpp
    store_tests.cpp
    relay_tests.cpp
    behavior_tests.cpp
    navigation_tests.cpp
    network_tests.cpp
    league_tests.cpp
    tactics_tests.cpp
    awareness_tests.cpp
    guard_tests.cpp
    partner_tests.cpp
    traffic_tests.cpp
    script_tests.cpp
    campaign_tests.cpp
    performance_tests.cpp
    editor_tests.cpp
    registry_tests.cpp
    runtime_tests.cpp
    job_tests.cpp
    patrol_tests.cpp
)
target_link_libraries(sentinel_tests PRIVATE sentinel_patrol sentinel_editor_model sentinel_dialogue sentinel_duo sentinel_duel sentinel_arena sentinel_tactics GTest::gtest_main)
target_compile_definitions(sentinel_tests PRIVATE REPLAY_TEST_DIR="${CMAKE_CURRENT_BINARY_DIR}/recorded")
target_compile_definitions(sentinel_tests PRIVATE RELAY_TEST_MAP="${PROJECT_SOURCE_DIR}/assets/relay07/sector.map")
sentinel_defaults(sentinel_tests)

include(GoogleTest)
gtest_discover_tests(sentinel_tests DISCOVERY_TIMEOUT 90 PROPERTIES TIMEOUT 45)
add_test(NAME ai.drill COMMAND SentinelAI)
add_test(NAME ai.partner COMMAND SentinelAI --partner)
add_test(NAME ai.transfer COMMAND SentinelAI --crowd)
add_test(NAME ai.script COMMAND SentinelAI --script)
add_test(NAME ai.campaign COMMAND SentinelAI --campaign)
add_test(NAME tactics.trace COMMAND SentinelAI --tactics-trace)
set_tests_properties(tactics.trace PROPERTIES TIMEOUT 120 PASS_REGULAR_EXPRESSION "7300000,3,line,adaptive,")
add_test(NAME tactics.benchmark COMMAND SentinelAI --tactics-bench 1)
set_tests_properties(tactics.benchmark PROPERTIES TIMEOUT 120 PASS_REGULAR_EXPRESSION "7300000,3,ace,adaptive,")
add_test(NAME tactics.log COMMAND SentinelAI --tactics-log 2 1 4 7300000)
set_tests_properties(tactics.log PROPERTIES TIMEOUT 45 PASS_REGULAR_EXPRESSION "actor,siege,siege,")
add_test(NAME tactics.invalid COMMAND SentinelAI --tactics-log 0 1 4 12)
add_test(NAME tactics.wrong_model COMMAND SentinelAI --tactics-bench 1 0 "${PROJECT_SOURCE_DIR}/assets/relay07/front/policies/final.policy")
set_tests_properties(tactics.invalid tactics.wrong_model PROPERTIES WILL_FAIL TRUE TIMEOUT 15)
add_test(NAME net.trace COMMAND SentinelServer --trace)
set(LEAGUE_ASSETS "${PROJECT_SOURCE_DIR}/assets/relay07/front/policies")
add_test(NAME league.trace COMMAND SentinelArena --trace "${LEAGUE_ASSETS}/final.policy")
set_tests_properties(league.trace PROPERTIES TIMEOUT 60 PASS_REGULAR_EXPRESSION "replay=verified")
add_test(NAME league.benchmark COMMAND SentinelArena --league "${LEAGUE_ASSETS}" 4)
set_tests_properties(league.benchmark PROPERTIES TIMEOUT 60 PASS_REGULAR_EXPRESSION "final,duelist,4,4030000,4,")
add_test(NAME league.balance COMMAND SentinelArena --balance "${LEAGUE_ASSETS}/final.policy" 8)
set_tests_properties(league.balance PROPERTIES TIMEOUT 60 PASS_REGULAR_EXPRESSION "4,12,5030000,8,")
add_test(NAME league.invalid COMMAND SentinelArena --record "${LEAGUE_ASSETS}/final.policy" 8 1 rush)
set_tests_properties(league.invalid PROPERTIES WILL_FAIL TRUE TIMEOUT 10)
add_test(NAME league.replay COMMAND SentinelArena --replay "${LEAGUE_ASSETS}/example.duel")
set_tests_properties(league.replay PROPERTIES TIMEOUT 30 PASS_REGULAR_EXPRESSION "blue_action,violet_action")
set_tests_properties(net.trace PROPERTIES TIMEOUT 120 PASS_REGULAR_EXPRESSION "2,714,won" FAIL_REGULAR_EXPRESSION ",no|,timeout|,lost")
add_test(NAME net.reject_bad_port COMMAND SentinelServer --host 127.0.0.1 65536)
set_tests_properties(net.reject_bad_port PROPERTIES WILL_FAIL TRUE TIMEOUT 10)
add_test(NAME ai.battle_trace COMMAND SentinelAI --battle-trace)
set_tests_properties(ai.battle_trace PROPERTIES PASS_REGULAR_EXPRESSION "battle=complete" TIMEOUT 120)
add_test(NAME ai.battle_bench COMMAND SentinelAI --battle-bench 259 24)
set_tests_properties(ai.battle_bench PROPERTIES PASS_REGULAR_EXPRESSION "parallel,259,4,12,24,.*yes" TIMEOUT 60)
add_test(NAME ai.battle_stress COMMAND SentinelAI --battle-stress 512 100)
set_tests_properties(ai.battle_stress PROPERTIES PASS_REGULAR_EXPRESSION "parallel,512,4,0,100,.*yes" TIMEOUT 90)
add_test(NAME ai.battle_refuse COMMAND SentinelAI --battle-bench 4097 20)
set_tests_properties(ai.battle_refuse PROPERTIES WILL_FAIL TRUE TIMEOUT 10)
set_tests_properties(ai.campaign PROPERTIES PASS_REGULAR_EXPRESSION "campaign=complete" TIMEOUT 120)
set_tests_properties(ai.script PROPERTIES PASS_REGULAR_EXPRESSION "script=complete" TIMEOUT 60)
add_test(NAME ai.script_memory COMMAND SentinelAI --script-stress)
set_tests_properties(ai.script_memory PROPERTIES PASS_REGULAR_EXPRESSION "effects=identical" TIMEOUT 90)
add_test(NAME ai.script_trace COMMAND SentinelAI --script-profile "${CMAKE_BINARY_DIR}/script-trace.json")
set_tests_properties(ai.script_trace PROPERTIES PASS_REGULAR_EXPRESSION "samples=2160" TIMEOUT 60)
set_tests_properties(ai.transfer PROPERTIES PASS_REGULAR_EXPRESSION "transfer=complete" TIMEOUT 120)
add_test(NAME ai.crowd_bench COMMAND SentinelAI --crowd-bench 257 12)
set_tests_properties(ai.crowd_bench PROPERTIES PASS_REGULAR_EXPRESSION "grid-parallel,4,7,12,12,.*yes" TIMEOUT 60)
add_test(NAME ai.crowd_reject COMMAND SentinelAI --crowd-bench 4097 10)
set_tests_properties(ai.crowd_reject PROPERTIES WILL_FAIL TRUE TIMEOUT 20)
set_tests_properties(ai.partner PROPERTIES PASS_REGULAR_EXPRESSION "partner=complete" TIMEOUT 60)
set_tests_properties(ai.drill PROPERTIES PASS_REGULAR_EXPRESSION "drill=complete" TIMEOUT 60)
add_test(NAME cli.patrol COMMAND SentinelCLI --ticks 900)
set_tests_properties(cli.patrol PROPERTIES PASS_REGULAR_EXPRESSION "ticks=900" TIMEOUT 60)
add_test(NAME cli.reject_negative COMMAND SentinelCLI --ticks -1)
set_tests_properties(cli.reject_negative PROPERTIES WILL_FAIL TRUE TIMEOUT 45)
add_test(NAME cli.profile COMMAND SentinelCLI --profile --ticks 900)
set_tests_properties(cli.profile PROPERTIES PASS_REGULAR_EXPRESSION "commands.flush +900" TIMEOUT 45)
add_test(NAME cli.bench COMMAND SentinelCLI --bench 5003 --ticks 12)
set_tests_properties(cli.bench PROPERTIES PASS_REGULAR_EXPRESSION "match=yes" TIMEOUT 60)
if(TARGET SentinelLab)
    add_test(NAME lab.offscreen COMMAND SentinelLab --smoke)
    set_tests_properties(lab.offscreen PROPERTIES TIMEOUT 60)
endif()
if(SENTINEL_GPU_TESTS)
    if(NOT TARGET SentinelRelay)
        message(FATAL_ERROR "GPU integration tests require the Windows relay application")
    endif()
    add_test(NAME relay.gpu COMMAND SentinelRelay --smoke "${CMAKE_BINARY_DIR}/gpu-report.txt")
    set_tests_properties(relay.gpu PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME editor.gpu COMMAND SentinelEditor --smoke "${CMAKE_BINARY_DIR}/editor-report.txt")
    set_tests_properties(editor.gpu PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME front.gpu COMMAND SentinelFront --smoke "${CMAKE_BINARY_DIR}/front-report.txt")
    set_tests_properties(front.gpu PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
endif()
