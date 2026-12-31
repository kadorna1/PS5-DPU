#ifndef PS5_DPU_H
#define PS5_DPU_H

#include <stddef.h>
#include <stdint.h>

#define DPU_MAX_FILES 32
#define DPU_MAX_NAME 96
#define DPU_DEVICE_COUNT 11

typedef struct {
    char label[8];
    char mount[128];
    int mounted;
} DpuDevice;

typedef struct {
    char name[DPU_MAX_NAME];
    uint64_t size;
    char sha256[65];
} DpuEntry;

typedef struct {
    char folder[256];
    int count;
    DpuEntry files[DPU_MAX_FILES];
} DpuArchive;

/* Every function returns 0 on success and writes a useful message to detail. */
int dpu_backup(DpuArchive *archive, char *detail, size_t detail_size);
int dpu_read(DpuArchive *archive, char *detail, size_t detail_size);
int dpu_verify(DpuArchive *archive, char *detail, size_t detail_size);
int dpu_restore(DpuArchive *archive, char *detail, size_t detail_size);
void dpu_discover(DpuDevice devices[DPU_DEVICE_COUNT]);
int dpu_select_storage(int index);
int dpu_selected_storage(void);

#endif
