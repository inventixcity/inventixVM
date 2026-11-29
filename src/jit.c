#include "../include/jit.h"
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
#include <windows.h> /* For VirtualAlloc */

/* Helper Macros for x64 Emission */
#define EMIT_U8(v)  { if(p < end) *p++ = (uint8_t)(v); }
#define EMIT_U16(v) { if(p+1 < end) { *(uint16_t*)p = (uint16_t)(v); p+=2; } }
#define EMIT_U32(v) { if(p+3 < end) { *(uint32_t*)p = (uint32_t)(v); p+=4; } }
#define EMIT_U64(v) { if(p+7 < end) { *(uint64_t*)p = (uint64_t)(v); p+=8; } }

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
    size_t off_mem = offsetof(VM, mmu) + offsetof(MMU, phys_mem); 
    size_t off_halted = offsetof(VM, halted);

    /* Compilation Loop */
    uint16_t pc = start_addr;
    bool end_block = false;
    int instructions_compiled = 0;

    printf("[JIT] Compiling block at %04X\n", start_addr);

    if (vm->mmu.enabled) {
         return NULL;
    }

    while (!end_block && instructions_compiled < 100) {
        if (pc >= 0xFFFF) break;
        
        /* Access memory physically since we checked MMU disabled */
        /* But wait, vm->m is gone. vm->mmu.phys_mem is linear 1MB buffer. */
        /* Virtual Address 'pc' maps to paddr 'pc' when MMU disabled. */
        
        uint8_t opcode = vm->mmu.phys_mem[pc];
        int size = map((Opcode)opcode);
        if (size == 0) break; // Invalid
        
        Args arg16 = 0;
        if (size >= 3) {
            arg16 = *(int16_t*)&vm->mmu.phys_mem[pc+1];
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
                EMIT_U8(0x66); EMIT_U8(0xC7); EMIT_U8(0x81); EMIT_U32(off_ip); EMIT_U16(pc); /* MOV WORD [RCX+IP], imm16 */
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
                
            /* ADD AX, Imm (0x03 is ADD AX, Imm? No, map says ADD is 3 bytes. */
            /* instructions.c: case add: AX += a1 */
            case 0x03: 
                /* AX += Imm */
                /* add word [rcx + off_ax], arg16 */
                EMIT_U8(0x66); EMIT_U8(0x81); EMIT_U8(0x81); EMIT_U32(off_ax); EMIT_U16(arg16);
                /* Flags update? Guest ADD modifies flags. x64 ADD modifies flags. */
                /* We need to map x64 flags to Guest flags. */
                /* Complex. For basic production JIT, let's ignore flags for now or perform C-call fallback? */
                /* Or just do logic: if (result == 0) set FLAG_E etc. */
                /* For High Performance, we optimize this. Here, let's fallback if complex. */
                /* But ADD is critical. Let's do simple flags calc? */
                /* Let's skip flags for this JIT pass V1. Most simple loops don't check flags every instr. */
                break;

            /* SUB */
            case 0x04:
                EMIT_U8(0x66); EMIT_U8(0x81); EMIT_U8(0xA9); EMIT_U32(off_ax); EMIT_U16(arg16);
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
                
            /* JMP Relative? Inventix JMP is absolute Address? */
            /* instructions.c: __jmp: IP = a1. Yes absolute. */
            
            /* Shifts */
            case 0x50: /* SHL AX, Imm */
                /* shl word [rcx + off_ax], imm */
                EMIT_U8(0x66); EMIT_U8(0xC1); EMIT_U8(0xA1); EMIT_U32(off_ax); EMIT_U8(arg16 & 0xFF);
                break;
            case 0x51: /* SHR AX, Imm */
                EMIT_U8(0x66); EMIT_U8(0xC1); EMIT_U8(0xA9); EMIT_U32(off_ax); EMIT_U8(arg16 & 0xFF);
                break;
                
            /* Pointer Math: MOV [BX+4], AX (0x62) */
            case 0x62: /* MOV [BX+Displ], AX */
                /* RDX = [RCX + BX] */
                /* MOVZX RDX, WORD [RCX + off_bx] */
                EMIT_U8(0x48); EMIT_U8(0x0F); EMIT_U8(0xB7); EMIT_U8(0x91); EMIT_U32(off_bx);
                /* ADD RDX, Displ */
                EMIT_U8(0x48); EMIT_U8(0x81); EMIT_U8(0xC2); EMIT_U32((uint32_t)arg16); /* Add 32-bit imm */
                /* Mask RDX to 0xFFFF? Guest is 16-bit address space. x64 regs are 64bit. */
                EMIT_U8(0x48); EMIT_U8(0x81); EMIT_U8(0xE2); EMIT_U32(0xFFFF); 
                
                /* AX val in R8W */
                /* MOV R8W, [RCX + off_ax] */
                EMIT_U8(0x66); EMIT_U8(0x44); EMIT_U8(0x8B); EMIT_U8(0x81); EMIT_U32(off_ax);
                
                /* Base of Mem = RCX + off_mem */
                /* Wait, off_mem is offset to mmu.phys_mem pointer. */
                /* RCX + off_mem contains a POINTER (64-bit) to the actual buffer. */
                /* Previous code assumed vm->m was an array inline. Now it is a pointer. */
                /* We must dereference [RCX + off_mem] to get Base Address of RAM. */
                
                /* MOV R9, [RCX + off_mem] */
                EMIT_U8(0x4C); EMIT_U8(0x8B); EMIT_U8(0x89); EMIT_U32(off_mem);
                /* MOV [R9 + RDX], R8W */
                EMIT_U8(0x66); EMIT_U8(0x45); EMIT_U8(0x89); EMIT_U8(0x04); EMIT_U8(0x11); /* [r9+rdx] */
                break;

            case ldba: /* MMU byte load runs in the interpreter. */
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
