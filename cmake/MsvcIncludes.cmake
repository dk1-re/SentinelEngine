# With a Chinese MSVC installation in a UTF-8 console, CMake's automatic
# decoding can corrupt /showIncludes. Ninja would then track zero headers.
# Check the raw bytes and override only a positively identified UTF-8 prefix.
set(probe_dir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/SentinelProbe")
file(MAKE_DIRECTORY "${probe_dir}")
file(WRITE "${probe_dir}/header.hpp" "\n")
file(WRITE "${probe_dir}/unit.cpp" "#include \"header.hpp\"\n")
execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" /nologo /showIncludes /Zs unit.cpp
    WORKING_DIRECTORY "${probe_dir}"
    OUTPUT_VARIABLE includes ERROR_VARIABLE includes ENCODING NONE
)
if(includes MATCHES "(注意: +包含文件: +)[A-Za-z]:")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1}")
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1}")
endif()
