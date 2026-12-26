#include "x86stub.h"

#include <string.h>

void x86_init(X86Stub *stub, uint8_t *code, size_t cap, uint32_t base) {
    stub->code = code;
    stub->cap = cap;
    stub->len = 0;
    stub->base = base;
    stub->failed = 0;
}

void x86_bytes(X86Stub *stub, const void *bytes, size_t count) {
    if (stub->failed || count > stub->cap - stub->len) {
        stub->failed = 1;
        return;
    }
    memcpy(stub->code + stub->len, bytes, count);
    stub->len += count;
}

void x86_u32(X86Stub *stub, uint32_t value) {
    uint8_t bytes[4];
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
    x86_bytes(stub, bytes, sizeof(bytes));
}

uint32_t x86_here(const X86Stub *stub) {
    return stub->base + (uint32_t)stub->len;
}

static void rel_to(X86Stub *stub, uint32_t target) {
    x86_u32(stub, target - (x86_here(stub) + 4));
}

void x86_jmp(X86Stub *stub, uint32_t target) {
    uint8_t op = 0xE9;
    x86_bytes(stub, &op, 1);
    rel_to(stub, target);
}

void x86_call(X86Stub *stub, uint32_t target) {
    uint8_t op = 0xE8;
    x86_bytes(stub, &op, 1);
    rel_to(stub, target);
}

void x86_jcc(X86Stub *stub, int condition, uint32_t target) {
    uint8_t op[2] = {0x0F, (uint8_t)condition};
    x86_bytes(stub, op, sizeof(op));
    rel_to(stub, target);
}

size_t x86_jcc_forward(X86Stub *stub, int condition) {
    uint8_t op[2] = {0x0F, (uint8_t)condition};
    size_t at;
    x86_bytes(stub, op, sizeof(op));
    at = stub->len;
    x86_u32(stub, 0);
    return at;
}

size_t x86_jmp_forward(X86Stub *stub) {
    uint8_t op = 0xE9;
    size_t at;
    x86_bytes(stub, &op, 1);
    at = stub->len;
    x86_u32(stub, 0);
    return at;
}

void x86_bind(X86Stub *stub, size_t rel_at) {
    uint32_t rel;
    if (stub->failed || rel_at + 4 > stub->len) {
        stub->failed = 1;
        return;
    }
    rel = (uint32_t)stub->len - (uint32_t)(rel_at + 4);
    stub->code[rel_at] = (uint8_t)rel;
    stub->code[rel_at + 1] = (uint8_t)(rel >> 8);
    stub->code[rel_at + 2] = (uint8_t)(rel >> 16);
    stub->code[rel_at + 3] = (uint8_t)(rel >> 24);
}

int x86_patch_jmp(uint8_t *site, uint32_t site_addr, size_t length, uint32_t target) {
    uint32_t rel = target - (site_addr + 5);
    if (length < 5) {
        return 0;
    }
    site[0] = 0xE9;
    site[1] = (uint8_t)rel;
    site[2] = (uint8_t)(rel >> 8);
    site[3] = (uint8_t)(rel >> 16);
    site[4] = (uint8_t)(rel >> 24);
    memset(site + 5, 0x90, length - 5);
    return 1;
}

uint32_t x86_rel_target(const uint8_t *rel, uint32_t rel_addr) {
    uint32_t value = (uint32_t)rel[0] | (uint32_t)rel[1] << 8 | (uint32_t)rel[2] << 16 | (uint32_t)rel[3] << 24;
    return rel_addr + 4 + value;
}
