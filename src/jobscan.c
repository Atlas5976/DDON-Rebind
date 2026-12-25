#include "jobscan.h"

#include <string.h>

static int read_u32(const JobScanMem *mem, uintptr_t addr, uint32_t *value) {
    return mem && mem->read && mem->read(mem->ctx, addr, value, sizeof(*value));
}

static int object_vtable_ok(const JobScanMem *mem, uintptr_t object) {
    uint32_t vtable = 0;
    if ((object & 3u) || object < 0x10000u || !mem || !mem->in_image) {
        return 0;
    }
    if (mem->in_image(mem->ctx, object)) {
        return 0;
    }
    if (!read_u32(mem, object, &vtable) || !vtable) {
        return 0;
    }
    return mem->in_image(mem->ctx, vtable);
}

static int player_info_id_ok(const JobScanMem *mem, uintptr_t info) {
    unsigned char id = 0;
    return mem->read(mem->ctx, info + JOB_CONTEXT_ID_OFF, &id, 1) && id == JOB_PLAYER_INFO_ID;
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
    if (!object_vtable_ok(mem, context) || !player_info_id_ok(mem, context)) {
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

int jobscan_manager_player(const JobScanMem *mem, uintptr_t manager, uintptr_t *player) {
    uint32_t vtable = 0;
    uint32_t list_vtable = 0;
    uint32_t context = 0;
    if (!mem || !mem->read || (manager & 3u) || manager < 0x10000u) {
        return 0;
    }
    if (!read_u32(mem, manager, &vtable) || !mem->in_image || !mem->in_image(mem->ctx, vtable)) {
        return 0;
    }
    if (!read_u32(mem, manager + JOB_MANAGER_LIST_OFF, &list_vtable) || !mem->in_image(mem->ctx, list_vtable)) {
        return 0;
    }
    if (!read_u32(mem, manager + JOB_MANAGER_LIST_OFF + JOB_MANAGER_LIST_STRIDE, &list_vtable) ||
        !mem->in_image(mem->ctx, list_vtable)) {
        return 0;
    }
    if (!read_u32(mem, manager + JOB_MANAGER_LIST_OFF + JOB_MANAGER_LIST_STRIDE * 2u, &list_vtable) ||
        !mem->in_image(mem->ctx, list_vtable)) {
        return 0;
    }
    if (!read_u32(mem, manager + JOB_MANAGER_PLAYER_OFF, &context) || context < 0x10000u || (context & 3u)) {
        return 0;
    }
    if (!read_u32(mem, context, &vtable) || !mem->in_image(mem->ctx, vtable)) {
        return 0;
    }
    if (!jobscan_player_context(mem, context)) {
        return 0;
    }
    if (player) {
        *player = context;
    }
    return 1;
}

int jobscan_player_context(const JobScanMem *mem, uintptr_t player) {
    uint32_t vtable = 0;
    unsigned char id = 0;
    if (!mem || !mem->read || !mem->in_image || (player & 3u) || player < 0x10000u) {
        return 0;
    }
    if (mem->in_image(mem->ctx, player)) {
        return 0;
    }
    if (!read_u32(mem, player, &vtable) || !mem->in_image(mem->ctx, vtable)) {
        return 0;
    }
    return mem->read(mem->ctx, player + JOB_CONTEXT_ID_OFF, &id, 1) && id == JOB_PLAYER_CONTEXT_ID;
}

static size_t read_context_prefix(const JobScanMem *mem, uintptr_t player, unsigned char *block, size_t cap) {
    size_t got = 0;
    while (got < cap) {
        size_t chunk = cap - got;
        size_t small;
        if (chunk > 1024u) {
            chunk = 1024u;
        }
        if (mem->read(mem->ctx, player + got, block + got, chunk)) {
            got += chunk;
            continue;
        }
        small = 0;
        while (small + 4u <= chunk && mem->read(mem->ctx, player + got + small, block + got + small, 4)) {
            small += 4u;
        }
        return got + small;
    }
    return got;
}

static int job_info_run(const unsigned char *block, size_t got, uint32_t info_off, const JobScanMem *mem) {
    uint32_t offset;
    int best = 0;
    if (info_off + JOB_PLAYER_INFO_BYTES > got) {
        return 0;
    }
    for (offset = 0; offset + 4u <= JOB_PLAYER_INFO_BYTES; offset += 4u) {
        uint32_t vtable = 0;
        uint32_t next;
        int run = 1;
        memcpy(&vtable, block + info_off + offset, sizeof(vtable));
        if (!vtable || !mem->in_image(mem->ctx, vtable)) {
            continue;
        }
        next = offset + JOB_INFO_STRIDE;
        while (next + 4u <= JOB_PLAYER_INFO_BYTES) {
            uint32_t seen = 0;
            memcpy(&seen, block + info_off + next, sizeof(seen));
            if (seen != vtable) {
                break;
            }
            run++;
            next += JOB_INFO_STRIDE;
        }
        if (run > best) {
            best = run;
        }
    }
    return best;
}

static int player_info_link(const JobScanMem *mem, uintptr_t info, uintptr_t *owner, uint32_t *job_off,
                           unsigned char *job_id) {
    uint32_t offset;
    if (!object_vtable_ok(mem, info) || !player_info_id_ok(mem, info)) {
        return 0;
    }
    for (offset = JOB_CONTEXT_OWNER_OFF; offset + 5u <= 64u; offset += 4u) {
        uint32_t owner_ptr = 0;
        unsigned char job = 0;
        if (!read_u32(mem, info + offset, &owner_ptr) || owner_ptr < 0x10000u || (owner_ptr & 3u)) {
            continue;
        }
        if (!object_vtable_ok(mem, owner_ptr) || !jobscan_owner_points_back(mem, owner_ptr, info)) {
            continue;
        }
        if (!mem->read(mem->ctx, info + offset + 4u, &job, 1)) {
            continue;
        }
        if (job != 0xFF && (job < 1 || job > 11)) {
            continue;
        }
        if (owner) {
            *owner = owner_ptr;
        }
        if (job_off) {
            *job_off = offset + 4u;
        }
        if (job_id) {
            *job_id = job;
        }
        return 1;
    }
    return 0;
}

int jobscan_find_player_info(const JobScanMem *mem, uintptr_t player, uintptr_t *info, uintptr_t *owner, int *job,
                            uint32_t *job_off) {
    unsigned char block[JOB_PLAYER_CONTEXT_BYTES];
    uint32_t offset;
    size_t got;
    int found = 0;
    int best_run = 0;
    uint32_t best_offset = 0;
    if (!mem || !mem->read || !mem->in_image || !player || !jobscan_player_context(mem, player)) {
        return 0;
    }
    got = read_context_prefix(mem, player, block, sizeof(block));
    if (got < JOB_PLAYER_INFO_BYTES) {
        return 0;
    }
    for (offset = 0; offset + JOB_PLAYER_INFO_BYTES <= got; offset += 4u) {
        unsigned char job_id = 0;
        uintptr_t found_owner = 0;
        uint32_t found_off = 0;
        int run;
        if (block[offset + JOB_CONTEXT_ID_OFF] != JOB_PLAYER_INFO_ID) {
            continue;
        }
        run = job_info_run(block, got, offset, mem);
        if (run < JOB_INFO_RUN) {
            continue;
        }
        if (!player_info_link(mem, player + offset, &found_owner, &found_off, &job_id)) {
            continue;
        }
        if (found && run < best_run) {
            continue;
        }
        if (found && run == best_run && offset < best_offset) {
            continue;
        }
        if (info) {
            *info = player + offset;
        }
        if (owner) {
            *owner = found_owner;
        }
        if (job_off) {
            *job_off = found_off;
        }
        if (job) {
            *job = (job_id >= 1 && job_id <= 11) ? job_id : 0;
        }
        best_run = run;
        best_offset = offset;
        found = 1;
    }
    return found;
}

int jobscan_read_info_job(const JobScanMem *mem, uintptr_t info, uint32_t job_off, int *job) {
    unsigned char job_id = 0;
    if (!mem || !mem->read || !info || job_off < 4u || !player_info_id_ok(mem, info)) {
        return 0;
    }
    if (!mem->read(mem->ctx, info + job_off, &job_id, 1)) {
        return 0;
    }
    if (job_id != 0xFF && (job_id < 1 || job_id > 11)) {
        return 0;
    }
    if (job) {
        *job = (job_id >= 1 && job_id <= 11) ? job_id : 0;
    }
    return 1;
}

int jobscan_logged_in_job(const JobScanMem *mem, uintptr_t info, uintptr_t owner, int *job) {
    unsigned char job_id = 0;
    uint32_t owner_ptr = 0;
    if (!mem || !mem->read || !info || !owner) {
        return 0;
    }
    if (!player_info_id_ok(mem, info)) {
        return 0;
    }
    if (!read_u32(mem, info + JOB_CONTEXT_OWNER_OFF, &owner_ptr) || owner_ptr != (uint32_t)owner) {
        return 0;
    }
    if (!jobscan_owner_points_back(mem, owner, info)) {
        return 0;
    }
    if (!mem->read(mem->ctx, info + JOB_CONTEXT_JOB_OFF, &job_id, 1)) {
        return 0;
    }
    if (job) {
        *job = (job_id >= 1 && job_id <= 11) ? job_id : 0;
    }
    return 1;
}

int jobscan_read_job(const JobScanMem *mem, uintptr_t context, uintptr_t owner, int *job) {
    unsigned char job_id = 0;
    uint32_t owner_ptr = 0;
    if (!mem || !mem->read || !context || !owner) {
        return 0;
    }
    if (!player_info_id_ok(mem, context)) {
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
