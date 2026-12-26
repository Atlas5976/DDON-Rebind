#ifndef PADBIND_CODEPATCH_H
#define PADBIND_CODEPATCH_H

#include "x86stub.h"

#include <stddef.h>
#include <stdint.h>

int code_readable(uintptr_t addr, size_t size);
int code_executable(uint32_t addr);
uint32_t code_read_u32(uint32_t addr);
/* Carves executable memory for a stub from a shared pool; NULL when full. */
uint8_t *code_stub_space(size_t bytes);
int code_finish_stub(X86Stub *stub);
/* Overwrites length bytes at site with a jmp to target. */
int code_patch_jmp(uintptr_t site, size_t length, uint32_t target);

#endif
