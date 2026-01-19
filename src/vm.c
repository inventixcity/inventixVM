#include "../include/inventix.h"
#include "../include/jit.h"
#include "../include/mmu.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

/* Opcode Map */
static IM instrmap[] = {
    { nop, 1, "NOP" },
    { hlt, 1, "HLT" },
    { add, 3, "ADD" }, { sub, 3, "SUB" }, { mul, 3, "MUL" }, { div_op, 3, "DIV" },
    { and_op, 3, "AND" }, { or_op, 3, "OR" }, { xor_op, 3, "XOR" }, { not_op, 1, "NOT" },
    { mov, 3, "MOV" },
       {0x09,3,"MOV"},{0x0a,3,"MOV"},{0x0b,3,"MOV"},{0x0c,3,"MOV"},
       {0x0d,3,"MOV"},{0x0e,3,"MOV"},{0x0f,3,"MOV"},
       {0x1C, 1, "MOV_BA"}, {0x1D, 1, "STBA"}, 
       {0x1E, 3, "MOV"}, {0x1F, 3, "MOV"},
       
    { ste, 1, "STE" }, { stg, 1, "STG" }, { stl, 1, "STL" }, { sth, 1, "STH" },
    { cle, 1, "CLE" }, { clg, 1, "CLG" }, { cll, 1, "CLL" }, { clh, 1, "CLH" },
    { push, 3, "PUSH" }, { pop, 3, "POP" },
    { cmp, 3, "CMP" }, { jmp, 3, "JMP" }, { je, 3, "JE" }, { jne, 3, "JNE" }, { jg, 3, "JG" }, { jl, 3, "JL" },
    { call, 3, "CALL" }, { ret, 1, "RET" },
    { int_op, 3, "INT" },

    { shl, 3, "SHL" }, { shr, 3, "SHR" },
    { mov_ax_bx_disp, 3, "MOV" }, { mov_ax_sp_disp, 3, "MOV" }, /* 3 bytes: Op + Imm16 Displ */
    { mov_bx_disp_ax, 3, "MOV" }, { mov_sp_disp_ax, 3, "MOV" }
};
#define IMs (sizeof(instrmap) / sizeof(struct s_instrmap))

int8 map(Opcode o) {
    IM *p;
    for (size_t i = 0; i < IMs; i++) {
        p = &instrmap[i];
        if (p->o == o) return p->s;
    }
    return 0;
}

const char* get_mnemonic(Opcode o) {
    IM *p;
    for (size_t i = 0; i < IMs; i++) {
        p = &instrmap[i];
        if (p->o == o) return p->mn;
    }
    return "???";
}

void error(VM* vm, Errorcode e) {
    int exitcode = -1;
    switch(e) {
        case ErrSegv:
            fprintf(stderr, "VM Segmentation fault at IP: 0x%04x\n", IP(vm));
            break;
        case ErrInstr:
            fprintf(stderr, "VM Illegal instruction at IP: 0x%04x\n", IP(vm));
            break;
        case SysHlt:
            fprintf(stderr, "System halted.\n");
            if (vm->shell_mode) {
                vm->halted = true;
                return; /* Return to execute loop, which will break */
            }
            exitcode = 0;
            break;
        case ErrMem:
             fprintf(stderr, "VM Memory Error\n");
             break;
    }
    if (vm) free(vm);
    exit(exitcode);
}

void execinstr_op(VM *vm, uint8_t opcode) {
    Opcode op = (Opcode)opcode;
    int size = map(op);
    Args a1 = 0;
    
    /* Pre-fetch operands using MMU */
    /* Accessing arguments. Note: IP has already been incremented by 'size'. */
    /* So arguments are at IP - size + 1, etc. */
    uint16_t pc = IP(vm) - size; 
    
    if (size >= 3) {
        /* Fetch 16-bit arg at PC+1 */
        a1 = (Args)mmu_read16(vm, pc + 1);
    }
    
    /* Dispatch */
    switch (op) {
        case nop: break;
        case hlt: error(vm, SysHlt); break;
        case mov:
        case mov_bx ... mov_m_dx:
        case mov_ind_bx_ax:
        case mov_ind_bx_al:
        case mov_ax_m:
        case mov_al_m:
        case mov_ax_bx_disp:
        case mov_ax_sp_disp:
        case mov_bx_disp_ax:
        case mov_sp_disp_ax:
            __mov(vm, op, a1);
            break;
        case shl:
        case shr:
            __math(vm, op, a1);
            break;
        case ste: SET_FLAG(vm, FLAG_E); break;
        case cle: CLR_FLAG(vm, FLAG_E); break;
        case stg: SET_FLAG(vm, FLAG_G); break;
        case clg: CLR_FLAG(vm, FLAG_G); break;
        case stl: SET_FLAG(vm, FLAG_L); break;
        case cll: CLR_FLAG(vm, FLAG_L); break;
        case push: __push(vm, a1); break;
        case pop:  __pop(vm, a1); break;
        case add:
        case sub:
        case mul:
        case div_op:
        case and_op:
        case or_op:
        case xor_op:
        case not_op:
            __math(vm, op, a1);
            break;
        case cmp:
            __cmp(vm, a1);
            break;
        case jmp: case je: case jne: case jg: case jl: case call:
             __jmp(vm, op, a1);
             break;
        case ret:
             __ret(vm);
             break;
        case int_op:
             __int(vm, a1);
             break;
        default: break;
    }
}
/* VM Memory Access Wrappers */
#define MEM_R8(vm, addr) mmu_read8(vm, addr)
#define MEM_W8(vm, addr, val) mmu_write8(vm, addr, val)
/* For direct pointer access (DANGEROUS with paging, used for instruction fetch buffer) 
   We should read opcode byte by byte or block read. 
   Interpreter optimization: If Paging Disabled, we can use pointer. 
   If Paging Enabled, instruction fetch must be translated.
*/
 
void execute(VM *vm) {
    /* Program *pp; Removed - can't use pointer to linear memory anymore */
    uint8_t opcode;
    int size;
    
    vm->halted = false; /* Reset halt state */

    if (vm->jit_enabled) printf("JIT Engine Active.\n");

restart_execution:
    /* JIT currently disabled until updated for MMU */
    if (vm->jit_enabled && !vm->mmu.enabled) {
        while(!vm->halted) {
             /* JIT Dispatch Loop */
             if (vm->jit_ctx) {
                 JITContext *ctx = (JITContext*)vm->jit_ctx;
                 /* Optimize check: Only compile if not in cache map or block not exists */
                 
                 /* Quick lookup - maybe unsafe if map is simple array.
                    ctx->cache is jit_func[65536]. */
                 jit_func f = ctx->cache[IP(vm)];

                 if (!f) {
                     f = jit_compile(vm, IP(vm));
                 }
                 
                 if (f) {
                     /* Execute JIT Block */
                     f(vm);
                     
                     /* JIT block returns. It might have halted or requested fallback. */
                     if (vm->halted) {
                         break;
                     }
                     if (IP(vm) >= 0x10000) { error(vm, ErrSegv); break; }
                 } else {
                     /* JIT Compilation Failed (Instruction not supported), use interpreter for one step */
                     goto interpret_step;
                 }
             } else {
                 goto interpret;
             }
             
             /* Poll Interupts / Timer every N loops? */
              {
                 uint32_t now = GetTickCount();
                 if (now - vm->last_tick >= 16) { 
                     vm->last_tick = now;
                     mmu_write16(vm, 0x0040, mmu_read16(vm, 0x0040) + 1);
                     if (vm->gpu.enabled) gpu_update(vm);
                     if (_kbhit()) { mmu_write8(vm, 0x0060, (uint8_t)_getch()); } 
                     else { mmu_write8(vm, 0x0060, 0); }
                 }
            }
        }
        return;
    }

interpret_step:
        /* Check JIT Fallback Entry */
        opcode = MEM_R8(vm, IP(vm));
        size = map((Opcode)opcode);

interpret:
    /* Loop uses manual fetch */
    while(!vm->halted) {
        opcode = MEM_R8(vm, IP(vm));
        size = map((Opcode)opcode);
        
        /* Debug Check */
        if (vm->debug_mode) {
            debugger_attach(vm);
        } else {
            /* Check Breakpoints */
            for (int i=0; i<vm->bp_count; i++) {
                if (IP(vm) == vm->breakpoints[i]) {
                    printf("[Breakpoint hit at %04x]\n", IP(vm));
                    debugger_attach(vm);
                    break;
                }
            }
        }
        
        /* Redundant sizing, but safe */
        if (size == 0) { error(vm, ErrInstr); break; }

        IP(vm) += size;
        
        /* Need to fetch args manually since we don't have linear memory pointer 'pp' */
        /* But 'execinstr_op' (not yet implemented) needs to know operands. */
        /* Let's implement fetch_args logic here or inside execinstr_op */
         
        execinstr_op(vm, opcode);
        
        /* 
           Since instruction handlers modify IP (JMP, RET), we simply continue. 
           We don't need to manually update 'pp' pointer because we fetch by IP every loop. 
        */

        /* --- Hardware Timer (60Hz Sync Limit & Memory Update) --- */
        {
             uint32_t now = GetTickCount();
             if (now - vm->last_tick >= 16) { /* ~60Hz */
                 vm->last_tick = now;
                 mmu_write16(vm, 0x0040, mmu_read16(vm, 0x0040) + 1); /* Increment Timer at 0x0040 */
                 
                 /* Update GPU Frame if enabled */
                 if (vm->gpu.enabled) gpu_update(vm);
                 
                 /* --- Memory Mapped Input --- */
                 if (_kbhit()) {
                     int ch = _getch();
                     mmu_write8(vm, 0x0060, (uint8_t)ch);
                 } else {
                     mmu_write8(vm, 0x0060, 0);
                 }
             }
        }
        
        if (vm->jit_enabled && !vm->debug_mode) {
             goto restart_execution;
        }
    }
}


/* Initialize subsystem pointers if needed */
void __vm_init_subsystems(VM* vm) {
    vfs_init(vm);
    mmu_init(vm); /* Init MMU */
    /* GPU init is deferred until mode set or explicit enable */
    vm->gpu.enabled = false;
    
    vm->last_tick = GetTickCount(); /* Windows specific implementation */
}

VM *virtualmachine() {
    VM *p = (VM *)malloc(sizeof(VM));
    if (!p) {
        errno = ErrMem;
        return NULL;
    }
    iv_zero(p, sizeof(VM));
    p->c.r.sp = 0xfffe; 
    
    /* Initialize subsystems */
    __vm_init_subsystems(p);

    return p;
}
