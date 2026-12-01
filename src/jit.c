#include "../include/jit.h"
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
#include <windows.h> /* For VirtualAlloc */

/* Helper Macros for x64 Emission */
#define EMIT_U8(v)  { if(p < end) *p++ = (uint8_t)(v); }
#define EMIT_U16(v) do { uint16_t imm = (uint16_t)(v); memcpy(p, &imm, 2); p += 2; } while (0)
#define EMIT_U32(v) do { uint32_t imm = (uint32_t)(v); memcpy(p, &imm, 4); p += 4; } while (0)

/* Offsets for VM struct access from RCX */
/* We use offsetof(VM, member) */

void jit_init(VM *vm) {
    JITContext *ctx = malloc(sizeof(JITContext));
    if (!ctx) return;
    
    /* Allocate 2MB executable memory */
    size_t size = 2 * 1024 * 1024;
    ctx->executable_memory = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    
    if (!ctx->executable_memory) {
        free(ctx);
        fprintf(stderr, "JIT: Failed to allocate executable memory.\n");
        return;
    }
    
    ctx->memory_size = size;
    ctx->current_offset = 0;
    memset(ctx->cache, 0, sizeof(ctx->cache));
    
    vm->jit_ctx = ctx;
    vm->jit_enabled = true;
    printf("JIT Compiler Initialized (x64 Backend)\n");
}

void jit_free(VM *vm) {
    if (vm->jit_ctx) {
        JITContext *ctx = (JITContext*)vm->jit_ctx;
        if (ctx->executable_memory) {
            VirtualFree(ctx->executable_memory, 0, MEM_RELEASE);
        }
        free(ctx);
        vm->jit_ctx = NULL;
    }
}

void jit_clear_cache(VM *vm) {
    if (vm->jit_ctx) {
        JITContext *ctx = (JITContext*)vm->jit_ctx;
        memset(ctx->cache, 0, sizeof(ctx->cache));
        ctx->current_offset = 0; /* Simple reset: overwrite old blocks */
    }
}

/* 
 * Compiler Core 
 * Compiles a basic block starting at `start_addr`.
 * Ends at branching instruction or arbitrary limit.
 */
jit_func jit_compile(VM *vm, uint16_t start_addr) {
    if (!vm->jit_ctx) return NULL;
    JITContext *ctx = (JITContext*)vm->jit_ctx;
    
    /* Check bounds */
    if (ctx->current_offset + JIT_BLOCK_SIZE > ctx->memory_size) {
        /* Out of memory - flush cache */
        jit_clear_cache(vm);
    }
    
    uint8_t *code_base = (uint8_t*)ctx->executable_memory + ctx->current_offset;
    uint8_t *p = code_base;
    uint8_t *end = p + JIT_BLOCK_SIZE;
    
    /* PROLOGUE */
    /* Windows x64 ABI: RCX = VM* */
    /* Preserve non-volatile registers if used. We'll use:
       RAX, RCX, RDX, R8, R9, R10, R11 (Volatile)
       RBX, RDI, RSI (Non-Volatile) - Save if used.
       We will use RCX as base for VM.
    */
    /* sub rsp, 8 (align) ? Standard leaf function doesn't need stack alloc if not calling functions */
    /* RET will return to C interpreter */
    
    /* Offsets */
    size_t off_ax = offsetof(VM, c) + offsetof(CPU, r) + offsetof(Registers, ax);
    size_t off_bx = offsetof(VM, c) + offsetof(CPU, r) + offsetof(Registers, bx);
    size_t off_cx = offsetof(VM, c) + offsetof(CPU, r) + offsetof(Registers, cx);
    size_t off_dx = offsetof(VM, c) + offsetof(CPU, r) + offsetof(Registers, dx);
    size_t off_ip = offsetof(VM, c) + offsetof(CPU, r) + offsetof(Registers, ip);
    size_t off_halted = offsetof(VM, halted);

    /* Compilation Loop */
    uint16_t pc = start_addr;
    bool end_block = false;
    int instructions_compiled = 0;

    if (vm->mmu.enabled) {
         return NULL;
    }

    while (!end_block && instructions_compiled < 100) {

        
        /* Access memory physically since we checked MMU disabled */
        /* But wait, vm->m is gone. vm->mmu.phys_mem is linear 1MB buffer. */
        /* Virtual Address 'pc' maps to paddr 'pc' when MMU disabled. */
        
        uint8_t opcode = vm->mmu.phys_mem[pc];
        int size = map((Opcode)opcode);
        if (!size || (uint32_t)pc + size > sizeof(Memory)) break;
        
        Args arg16 = 0;
        if (size >= 3) {
            arg16 = vm->mmu.phys_mem[pc+1] | (vm->mmu.phys_mem[pc+2] << 8);
        }

        /* Emit Code for Opcode */
        switch (opcode) {
            case 0x01: /* NOP */
                EMIT_U8(0x90);
                break;
                
            case 0x02: /* HLT */
                /* Set halted = 1 */
                /* MOV BYTE [RCX + off_halted], 1 */
                EMIT_U8(0xC6); EMIT_U8(0x81); EMIT_U32(off_halted); EMIT_U8(0x01);
                
                /* Update IP to current PC so interpreter sees HLT/finishes */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ip); EMIT_U16(pc + 1); /* IP follows HLT, as in the interpreter. */
                EMIT_U8(0xC3); /* RET */
                end_block = true;
                break;

            /* MOV AX, Imm (0x08) */
            case 0x08: 
                /* mov ax, imm16 */
                /* mov word [rcx + off_ax], arg16 */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ax); EMIT_U16(arg16);
                break;
                
            case 0x09: /* MOV BX, Imm */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_bx); EMIT_U16(arg16);
                break;
            case 0x0A: /* MOV CX, Imm */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_cx); EMIT_U16(arg16);
                break;
            case 0x0B: /* MOV DX, Imm */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_dx); EMIT_U16(arg16);
                break;
                
            /* Control Flow: JMP (0x31) */
            case 0x31: /* JMP Imm16 */
                /* Update IP = Imm16 */
                /* MOV WORD [RCX+IP], Imm16 */
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ip); EMIT_U16(arg16);
                /* RET to trampoline to re-dispatch */
                EMIT_U8(0xC3);
                end_block = true;
                break;
                
            /* Flag-setting arithmetic and guest memory accesses use the interpreter. */
            case ldba: /* MMU byte accesses run in the interpreter. */
            case ldb_bx_disp:
            case stb_bx_disp:
            default:
                /* Fallback to interpreter for complex/unimplemented ops */
                if (instructions_compiled == 0) {
                     /* Bailout immediately if the first instruction is not supported */
                     return NULL;
                }

                /* Update IP to current PC so interpreter knows where to resume */
                 EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ip); EMIT_U16(pc);
                 EMIT_U8(0xC3); /* RET */
                 end_block = true;
                 break;
        }

        pc += size;
        instructions_compiled++;
        
        /* If we just compiled an instruction that didn't end block, and we hit limit, 
           we must ensure we update IP at end of block so next block runs */
    }
    
    if (!instructions_compiled) return NULL;
    if (!end_block) {
        /* End of block logic: Update IP to next instruction and return */
        EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ip); EMIT_U16(pc);
        EMIT_U8(0xC3); /* RET */
    }

    /* Update Context */
    ctx->current_offset += (p - code_base);
    
    /* Store in Cache */
    ctx->cache[start_addr] = (jit_func)code_base;
    
    return (jit_func)code_base;
}


#else
void jit_init(VM *vm) {
    vm->jit_enabled = false;
    fprintf(stderr, "JIT requires Windows x64. Using the interpreter.\n");
}

void jit_free(VM *vm) { (void)vm; }
void jit_clear_cache(VM *vm) { (void)vm; }
jit_func jit_compile(VM *vm, uint16_t addr) {
    (void)vm;
    (void)addr;
    return NULL;
}
#endif
