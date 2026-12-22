include(FetchContent)
FetchContent_Declare(sentinel_lua_source
    URL "${PROJECT_SOURCE_DIR}/third_party/lua-5.4.8.tar.gz"
    URL_HASH SHA256=4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(sentinel_lua_source)
# Compile the VM, parser and auxiliary API. No standalone tools, OS, package
# loader, standard libraries or runtime DLLs are needed by gameplay scripts.
set(lua_dir "${sentinel_lua_source_SOURCE_DIR}/src")
add_library(sentinel_lua STATIC)
foreach(unit lapi lauxlib lcode lctype ldebug ldo ldump lfunc lgc llex lmem
             lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio)
    target_sources(sentinel_lua PRIVATE "${lua_dir}/${unit}.c")
endforeach()
target_include_directories(sentinel_lua SYSTEM PUBLIC "${lua_dir}")
if(UNIX)
    target_link_libraries(sentinel_lua PRIVATE m)
endif()
