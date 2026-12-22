#pragma once
#include <stdint.h>
#if defined(_WIN32) && defined(sentinel_arena_EXPORTS)
#define ARENA_API __declspec(dllexport)
#elif defined(_WIN32)
#define ARENA_API __declspec(dllimport)
#else
#define ARENA_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
// Buffers are contiguous and caller-owned. All methods return 0 on success.
// No C++ exception, allocation or runtime-owned string crosses the ABI.
ARENA_API int arena_version(void);
ARENA_API void* arena_create(int count);
ARENA_API void arena_destroy(void* batch);
// Rules [N,3] = seed, map, goal. A negative map leaves the row untouched.
ARENA_API int arena_reset(void* batch,int count,const int32_t* rules);
// Observations [N,2,32], masks [N,2,6], scripted actions [N,2,4].
ARENA_API int arena_read(void* batch,int count,float* obs,int32_t* masks,int32_t* scripts);
// Actions [N,2], rewards [N,2], stats [N,6] = outcome,turn,score0,score1,hp0,hp1.
// A rejected call leaves the entire batch untouched. Reset completed rows before the next step.
ARENA_API int arena_step(void* batch,int count,const int32_t* actions,float* rewards,int32_t* stats);
// Evaluate the deployment format against any contiguous [count,32] test set.
ARENA_API int arena_predict(const char* model,int length,int count,const float* obs,
                            const int32_t* masks,float* probabilities);
#ifdef __cplusplus
}
#endif
