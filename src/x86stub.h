#ifndef X86STUB_H
#define X86STUB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Emits 32-bit x86 into a buffer that will run at address base. Branch
 * targets are absolute; labels are byte offsets into the stub. */
typedef struct X86Stub {
    uint8_t *code;
    size_t cap;
    size_t len;
    uint32_t base;
    int failed;
} X86Stub;

enum {
    X86_JE = 0x84,
    X86_JNE = 0x85
};

void x86_init(X86Stub *stub, uint8_t *code, size_t cap, uint32_t base);
void x86_bytes(X86Stub *stub, const void *bytes, size_t count);
void x86_u32(X86Stub *stub, uint32_t value);
void x86_jmp(X86Stub *stub, uint32_t target);
void x86_call(X86Stub *stub, uint32_t target);
void x86_jcc(X86Stub *stub, int condition, uint32_t target);
/* Emits a jcc whose target is patched later with x86_bind. Returns the
 * offset of the rel32 field. */
size_t x86_jcc_forward(X86Stub *stub, int condition);
size_t x86_jmp_forward(X86Stub *stub);
void x86_bind(X86Stub *stub, size_t rel_at);
uint32_t x86_here(const X86Stub *stub);

/* Writes a rel32 jmp at site followed by nops up to length bytes. */
int x86_patch_jmp(uint8_t *site, uint32_t site_addr, size_t length, uint32_t target);
uint32_t x86_rel_target(const uint8_t *rel, uint32_t rel_addr);

#ifdef __cplusplus
}
#endif

#endif
