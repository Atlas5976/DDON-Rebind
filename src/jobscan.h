#ifndef JOBSCAN_H
#define JOBSCAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JOB_CONTEXT_OWNER_OFF 16
#define JOB_CONTEXT_JOB_OFF 20
#define JOB_OWNER_SCAN_BYTES 12096

typedef struct JobScanMem {
    int (*read)(void *ctx, uintptr_t addr, void *dst, size_t size);
    int (*in_image)(void *ctx, uintptr_t addr);
    void *ctx;
} JobScanMem;

int jobscan_match(const JobScanMem *mem, uintptr_t context, int *job, uintptr_t *owner);
int jobscan_owner_points_back(const JobScanMem *mem, uintptr_t owner, uintptr_t context);
int jobscan_read_job(const JobScanMem *mem, uintptr_t context, uintptr_t owner, int *job);

#ifdef __cplusplus
}
#endif

#endif
