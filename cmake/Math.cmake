include(FetchContent)
FetchContent_Declare(glm
    URL "${PROJECT_SOURCE_DIR}/third_party/glm-1.0.1.tar.gz"
    URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c
    SOURCE_SUBDIR sentinel-headers-only
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)
FetchContent_MakeAvailable(glm)
add_library(sentinel_math INTERFACE)
target_include_directories(sentinel_math SYSTEM INTERFACE "${glm_SOURCE_DIR}")
