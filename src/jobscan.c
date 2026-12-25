#include "jobscan.h"

#include <string.h>

static int read_u32(const JobScanMem *mem, uintptr_t addr, uint32_t *value) {
    return mem && mem->read && mem->read(mem->ctx, addr, value, sizeof(*value));
}

static int object_vtable_ok(const JobScanMem *mem, uintptr_t object) {
    uint32_t vtable = 0;
    if ((object & 3u) || !read_u32(mem, object, &vtable) || !vtable) {
        return 0;
    }
    return mem->in_image && mem->in_image(mem->ctx, vtable);
}

static int scan_owner_bytes(const unsigned char *bytes, size_t size, uint32_t context) {
    size_t offset;
    for (offset = 0; offset + 4u <= size; offset += 4u) {
        uint32_t value = 0;
        memcpy(&value, bytes + offset, sizeof(value));
        if (value == context) {
            return 1;
        }
    }
    return 0;
}

int jobscan_owner_points_back(const JobScanMem *mem, uintptr_t owner, uintptr_t context) {
    unsigned char block[1024];
    uint32_t offset = 0;
    if (!mem || !mem->read || !owner || !context) {
        return 0;
    }
    while (offset + 4u <= JOB_OWNER_SCAN_BYTES) {
        uint32_t chunk = JOB_OWNER_SCAN_BYTES - offset;
        uint32_t pos;
        if (chunk > sizeof(block)) {
            chunk = (uint32_t)sizeof(block);
        }
        chunk &= ~3u;
        if (mem->read(mem->ctx, owner + offset, block, chunk)) {
            if (scan_owner_bytes(block, chunk, (uint32_t)context)) {
                return 1;
            }
            offset += chunk;
            continue;
        }
        for (pos = 0; pos + 4u <= chunk; pos += 4u) {
            uint32_t value = 0;
            if (!read_u32(mem, owner + offset + pos, &value)) {
                return 0;
            }
            if (value == (uint32_t)context) {
                return 1;
            }
        }
        offset += chunk;
    }
    return 0;
}

int jobscan_match(const JobScanMem *mem, uintptr_t context, int *job, uintptr_t *owner) {
    uint32_t owner_ptr = 0;
    unsigned char job_id = 0;
    if (!mem || !mem->read || (context & 3u) || context < 0x10000u) {
        return 0;
    }
    if (!object_vtable_ok(mem, context)) {
        return 0;
    }
    if (!read_u32(mem, context + JOB_CONTEXT_OWNER_OFF, &owner_ptr) || owner_ptr < 0x10000u || (owner_ptr & 3u)) {
        return 0;
    }
    if (!mem->read(mem->ctx, context + JOB_CONTEXT_JOB_OFF, &job_id, 1) || job_id < 1 || job_id > 11) {
        return 0;
    }
    if (!object_vtable_ok(mem, owner_ptr)) {
        return 0;
    }
    if (!jobscan_owner_points_back(mem, owner_ptr, context)) {
        return 0;
    }
    if (job) {
        *job = job_id;
    }
    if (owner) {
        *owner = owner_ptr;
    }
    return 1;
}

int jobscan_read_job(const JobScanMem *mem, uintptr_t context, uintptr_t owner, int *job) {
    unsigned char job_id = 0;
    uint32_t owner_ptr = 0;
    if (!mem || !mem->read || !context || !owner) {
        return 0;
    }
    if (!read_u32(mem, context + JOB_CONTEXT_OWNER_OFF, &owner_ptr) || owner_ptr != (uint32_t)owner) {
        return 0;
    }
    if (!mem->read(mem->ctx, context + JOB_CONTEXT_JOB_OFF, &job_id, 1) || job_id < 1 || job_id > 11) {
        return 0;
    }
    if (!jobscan_owner_points_back(mem, owner, context)) {
        return 0;
    }
    if (job) {
        *job = job_id;
    }
    return 1;
}
