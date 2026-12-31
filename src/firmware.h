#ifndef PS5_DPU_FIRMWARE_H
#define PS5_DPU_FIRMWARE_H
#include <stdint.h>
typedef struct {
    uint32_t raw;
    char version[16];
    char source[24];
    int kstuff_table;
} DpuFirmware;
void dpu_detect_firmware(DpuFirmware *out);
#endif
