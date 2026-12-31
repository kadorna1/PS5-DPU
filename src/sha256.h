#ifndef PS5_DPU_SHA256_H
#define PS5_DPU_SHA256_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t h[8]; uint64_t bits; uint8_t block[64]; size_t used; } DpuSha256;
void dpu_sha256_init(DpuSha256 *s);
void dpu_sha256_update(DpuSha256 *s, const void *data, size_t length);
void dpu_sha256_final(DpuSha256 *s, char out[65]);
#endif
