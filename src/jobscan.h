#ifndef JOBSCAN_H
#define JOBSCAN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JOB_CONTEXT_ID_OFF 4
#define JOB_CONTEXT_OWNER_OFF 16
#define JOB_CONTEXT_JOB_OFF 20
#define JOB_PLAYER_INFO_ID 4
#define JOB_PLAYER_CONTEXT_ID 2
#define JOB_PLAYER_INFO_BYTES 5944
#define JOB_OWNER_SCAN_BYTES 12096
#define JOB_MANAGER_PLAYER_OFF 32
#define JOB_MANAGER_LIST_OFF 68
#define JOB_MANAGER_LIST_STRIDE 16
#define JOB_PLAYER_CONTEXT_BYTES 15008
#define JOB_INFO_STRIDE 104
#define JOB_INFO_RUN 8

typedef struct JobScanMem {
    int (*read)(void *ctx, uintptr_t addr, void *dst, size_t size);
    int (*in_image)(void *ctx, uintptr_t addr);
    void *ctx;
} JobScanMem;

int jobscan_match(const JobScanMem *mem, uintptr_t context, int *job, uintptr_t *owner);
int jobscan_owner_points_back(const JobScanMem *mem, uintptr_t owner, uintptr_t context);
int jobscan_read_job(const JobScanMem *mem, uintptr_t context, uintptr_t owner, int *job);
int jobscan_manager_player(const JobScanMem *mem, uintptr_t manager, uintptr_t *player);
int jobscan_find_player_info(const JobScanMem *mem, uintptr_t player, uintptr_t *info, uintptr_t *owner, int *job,
                            uint32_t *job_off);
int jobscan_logged_in_job(const JobScanMem *mem, uintptr_t info, uintptr_t owner, int *job);
int jobscan_read_info_job(const JobScanMem *mem, uintptr_t info, uint32_t job_off, int *job);
int jobscan_player_context(const JobScanMem *mem, uintptr_t player);

#ifdef __cplusplus
}
#endif

#endif
