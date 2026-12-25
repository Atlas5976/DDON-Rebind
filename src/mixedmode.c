#include "mixedmode.h"

#include <string.h>

typedef struct ModeLoad {
    int kind;
    uint32_t address;
    int32_t disp;
    int reg;
    int at;
} ModeLoad;

static uint32_t read_u32(const unsigned char *code) {
    uint32_t value;
    memcpy(&value, code, sizeof(value));
    return value;
}

static int32_t read_i32(const unsigned char *code) {
    int32_t value;
    memcpy(&value, code, sizeof(value));
    return value;
}

static int reg_from_modrm(unsigned char modrm) {
    return (modrm >> 3) & 7;
}

static int decode_load(const unsigned char *code, int len, int at, ModeLoad *load) {
    unsigned char op;
    unsigned char modrm;
    if (at < 0 || at >= len) {
        return 0;
    }
    op = code[at];
    if (op == 0xA1 && at + 5 <= len) {
        load->kind = MIXED_MODE_ABSOLUTE;
        load->address = read_u32(code + at + 1);
        load->disp = 0;
        load->reg = 0;
        load->at = at;
        return 5;
    }
    if (op != 0x8B || at + 2 > len) {
        return 0;
    }
    modrm = code[at + 1];
    if ((modrm & 0xC7) == 0x05 && at + 6 <= len) {
        load->kind = MIXED_MODE_ABSOLUTE;
        load->address = read_u32(code + at + 2);
        load->disp = 0;
        load->reg = reg_from_modrm(modrm);
        load->at = at;
        return 6;
    }
    /* mov r32, [ecx+disp8] or [ecx+disp32]. thiscall keeps the input manager in ecx. */
    if ((modrm & 0xC7) == 0x41 && at + 3 <= len) {
        load->kind = MIXED_MODE_THIS;
        load->address = 0;
        load->disp = (int32_t)(signed char)code[at + 2];
        load->reg = reg_from_modrm(modrm);
        load->at = at;
        return 3;
    }
    if ((modrm & 0xC7) == 0x81 && at + 6 <= len) {
        load->kind = MIXED_MODE_THIS;
        load->address = 0;
        load->disp = read_i32(code + at + 2);
        load->reg = reg_from_modrm(modrm);
        load->at = at;
        return 6;
    }
    return 0;
}

static int decode_pointer_load(const unsigned char *code, int len, int at, const ModeLoad *base, ModeLoad *load) {
    unsigned char modrm;
    int bytes;
    if (!base || base->kind != MIXED_MODE_ABSOLUTE || at + 2 > len || code[at] != 0x8B) {
        return 0;
    }
    modrm = code[at + 1];
    if ((modrm & 0xC0) == 0x40 && (modrm & 7) == base->reg && at + 3 <= len) {
        load->kind = MIXED_MODE_POINTER;
        load->address = base->address;
        load->disp = (int32_t)(signed char)code[at + 2];
        load->reg = reg_from_modrm(modrm);
        load->at = at;
        return 3;
    }
    if ((modrm & 0xC0) == 0x80 && (modrm & 7) == base->reg && at + 6 <= len) {
        load->kind = MIXED_MODE_POINTER;
        load->address = base->address;
        load->disp = read_i32(code + at + 2);
        load->reg = reg_from_modrm(modrm);
        load->at = at;
        bytes = 6;
        return bytes;
    }
    return 0;
}

static int same_ref(const ModeLoad *load, const MixedModeRef *ref) {
    return load->kind == ref->kind && load->address == ref->address && load->disp == ref->disp;
}

static void remember(const ModeLoad *load, MixedModeRef *ref, int *pad_gate, int *key_gate, int gate) {
    MixedModeRef next;
    next.kind = load->kind;
    next.address = load->address;
    next.disp = load->disp;
    if (ref->kind == MIXED_MODE_NONE) {
        *ref = next;
    } else if (!same_ref(load, ref)) {
        return;
    }
    if (gate == 0) {
        *pad_gate = 1;
    } else {
        *key_gate = 1;
    }
}

static int imm8_alu(const unsigned char *code, int len, int at, int reg, unsigned char group, unsigned char imm) {
    if (at + 3 > len || code[at] != 0x83 || code[at + 2] != imm) {
        return 0;
    }
    return code[at + 1] == (unsigned char)(0xC0 | (group << 3) | reg);
}

static int mode_gate(const unsigned char *code, int len, int at, int reg) {
    int i;
    int saw_or = 0;
    int saw_dec = 0;
    for (i = 0; i < 12 && at + i + 1 < len; i++) {
        int here = at + i;
        if (imm8_alu(code, len, here, reg, 1, 2) ||
            (reg == 0 && here + 5 <= len && code[here] == 0x0D && read_u32(code + here + 1) == 2)) {
            saw_or = 1;
        }
        if ((code[here] == (unsigned char)(0x48 + reg)) || imm8_alu(code, len, here, reg, 5, 1)) {
            saw_dec = 1;
        }
        if (saw_or && (imm8_alu(code, len, here, reg, 7, 2) ||
                       (reg == 0 && here + 5 <= len && code[here] == 0x3D && read_u32(code + here + 1) == 2))) {
            return 0;
        }
        if (saw_dec && (imm8_alu(code, len, here, reg, 7, 1) || imm8_alu(code, len, here, reg, 7, 2))) {
            return 1;
        }
    }
    return -1;
}

int mixed_find_mode(const unsigned char *code, int len, MixedModeRef *out) {
    MixedModeRef ref;
    ModeLoad loads[32];
    int load_count = 0;
    int pad_gate = 0;
    int key_gate = 0;
    int at;
    if (!code || len < 8 || !out) {
        return 0;
    }
    memset(&ref, 0, sizeof(ref));
    for (at = 0; at < len; at++) {
        ModeLoad load;
        int size = decode_load(code, len, at, &load);
        int gate;
        int i;
        if (size) {
            if (load_count < (int)(sizeof(loads) / sizeof(loads[0]))) {
                loads[load_count++] = load;
            } else {
                memmove(loads, loads + 1, sizeof(loads) - sizeof(loads[0]));
                loads[load_count - 1] = load;
            }
            for (i = 0; i < load_count; i++) {
                ModeLoad pointed;
                if (decode_pointer_load(code, len, at + size, &loads[i], &pointed)) {
                    load = pointed;
                    break;
                }
            }
        }
        gate = -1;
        for (i = load_count - 1; i >= 0; i--) {
            if (at - loads[i].at > 24) {
                continue;
            }
            gate = mode_gate(code, len, at, loads[i].reg);
            if (gate >= 0) {
                remember(&loads[i], &ref, &pad_gate, &key_gate, gate);
                break;
            }
        }
        if (size) {
            ModeLoad pointed;
            for (i = 0; i < load_count; i++) {
                if (!decode_pointer_load(code, len, at, &loads[i], &pointed)) {
                    continue;
                }
                gate = mode_gate(code, len, at + 3, pointed.reg);
                if (gate < 0) {
                    gate = mode_gate(code, len, at + 6, pointed.reg);
                }
                if (gate >= 0) {
                    remember(&pointed, &ref, &pad_gate, &key_gate, gate);
                }
            }
        }
    }
    if (ref.kind == MIXED_MODE_NONE || !pad_gate || !key_gate) {
        return 0;
    }
    *out = ref;
    return 1;
}
