#pragma once
#include <stdint.h>
#if defined(_WIN32) && defined(sentinel_tactics_EXPORTS)
#define TAC_API __declspec(dllexport)
#elif defined(_WIN32)
#define TAC_API __declspec(dllimport)
#else
#define TAC_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
// One handle per trainer. Arrays are contiguous, caller-owned, and sized for count.
// 0 success, 1 rejected before stepping, 2 unexpected failure (discard handle).
TAC_API int tac_version(void);
TAC_API void* tac_create(int count,int workers,const char* json,int length);
TAC_API void tac_destroy(void* handle);
// [N,3] seed, sector (0..2 or -1 to skip), pilot (0..2).
TAC_API int tac_reset(void* handle,int count,const int32_t* rules);
// [N,24] observations, [N,5] action masks.
TAC_API int tac_read(void* handle,int count,float* obs,int32_t* masks);
// [N] orders, [N] rewards, [N,5] result (0 live,1 player won,2 lost,3 cap), ticks, HP, core, kills.
TAC_API int tac_step(void* handle,int count,const int32_t* actions,float* rewards,int32_t* results);
TAC_API int tac_predict(const char* model,int length,int count,const float* obs,
                        const int32_t* masks,float* probabilities);
#ifdef __cplusplus
}
#endif
