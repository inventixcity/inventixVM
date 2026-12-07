/* C API exported to JavaScript by the WebAssembly build.
 *
 * One VM lives at a time. A session is: ivm_reset, ivm_assemble, optional
 * ivm_load calls, then any mix of ivm_run and ivm_step. Registers, flags, the
 * framebuffer and the retired-instruction count can be read at any point. */
#include "inventix.h"
#include "mmu.h"
#include <emscripten.h>

static VM *vm;
static bool started;
static int error_line;
static uint8_t frame[FRAME_SIZE];

static void release(void) {
    if (!vm) return;
    mmu_free(vm);
    free(vm);
    vm = NULL;
}

/* Discards the current VM and creates a fresh one. Returns 0, or -1 when out of memory. */
EMSCRIPTEN_KEEPALIVE int ivm_reset(void) {
    release();
    started = false;
    error_line = 0;
    vm = virtualmachine();
    if (!vm || !vm->mmu.phys_mem) { release(); return -1; }
    vm->gpu.headless = true;
    vm->no_host_fs = true;
    return 0;
}

/* Assembles NUL-terminated source at address 0. Returns the number of bytes
 * written, or -1 on error; ivm_error_line then gives the 1-based line. */
EMSCRIPTEN_KEEPALIVE int ivm_assemble(const char *source) {
    if (!vm) return -1;
    int size = assemble_quiet(vm, source, 0, &error_line);
    return size < 0 ? -1 : size;
}

EMSCRIPTEN_KEEPALIVE int ivm_error_line(void) { return error_line; }

/* Copies length bytes to physical memory at address, as --load does.
 * Returns 0, or -1 if the bytes would run past the end of the 64 KB space. */
EMSCRIPTEN_KEEPALIVE int ivm_load(uint32_t address, const uint8_t *bytes, uint32_t length) {
    if (!vm || address > sizeof(Memory) || length > sizeof(Memory) - address) return -1;
    iv_copy(vm->mmu.phys_mem + address, bytes, length);
    return 0;
}

/* Interprets up to budget instructions. Returns 1 once the VM has stopped
 * (HLT, guest exit or fault), 0 if the budget ran out first, -1 without a VM. */
EMSCRIPTEN_KEEPALIVE int ivm_run(uint32_t budget) {
    if (!vm) return -1;
    if (!started) { vm_begin(vm); started = true; }
    for (uint32_t n = 0; n < budget && !vm->halted; n++) vm_step(vm);
    return vm->halted;
}

EMSCRIPTEN_KEEPALIVE int ivm_step(void) { return ivm_run(1); }

EMSCRIPTEN_KEEPALIVE int ivm_halted(void) { return vm && vm->halted; }
EMSCRIPTEN_KEEPALIVE int ivm_exit_code(void) { return vm ? vm->exit_code : -1; }
EMSCRIPTEN_KEEPALIVE const char *ivm_exit_reason(void) {
    return vm && started ? vm->exit_reason : "";
}

/* 0 AX, 1 BX, 2 CX, 3 DX, 4 SP, 5 IP, 6 FLAGS. Unknown indexes read as 0. */
EMSCRIPTEN_KEEPALIVE uint32_t ivm_reg(int index) {
    if (!vm) return 0;
    switch (index) {
        case 0: return AX(vm);
        case 1: return BX(vm);
        case 2: return CX(vm);
        case 3: return DX(vm);
        case 4: return SP(vm);
        case 5: return IP(vm);
        case 6: return FLAGS(vm);
        default: return 0;
    }
}

/* A double holds every count below 2^53 exactly, and JavaScript reads it without BigInt. */
EMSCRIPTEN_KEEPALIVE double ivm_retired(void) { return vm ? (double)vm->retired : 0; }
EMSCRIPTEN_KEEPALIVE uint32_t ivm_presents(void) { return vm ? (uint32_t)vm->gpu.presents : 0; }

/* Returns a 4096-byte copy of video memory at VIDEO_BASE, one palette index per pixel. */
EMSCRIPTEN_KEEPALIVE const uint8_t *ivm_framebuffer(void) {
    if (!vm) return NULL;
    for (int i = 0; i < FRAME_SIZE; i++) frame[i] = mmu_read8(vm, (uint16_t)(VIDEO_BASE + i));
    return frame;
}
