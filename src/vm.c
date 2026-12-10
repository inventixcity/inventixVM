#include "../include/inventix.h"
#include "../include/jit.h"
#include "../include/mmu.h"
#include "platform.h"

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
       {ldba, 1, "LDBA"}, {0x1E, 3, "MOV"}, {0x1F, 3, "MOV"},
       
    { ste, 1, "STE" }, { stg, 1, "STG" }, { stl, 1, "STL" }, { sth, 1, "STH" },
    { cle, 1, "CLE" }, { clg, 1, "CLG" }, { cll, 1, "CLL" }, { clh, 1, "CLH" },
    { push, 3, "PUSH" }, { pop, 3, "POP" },
    { cmp, 3, "CMP" }, { jmp, 3, "JMP" }, { je, 3, "JE" }, { jne, 3, "JNE" }, { jg, 3, "JG" }, { jl, 3, "JL" },
    { call, 3, "CALL" }, { ret, 1, "RET" },
    { int_op, 3, "INT" },

    { shl, 3, "SHL" }, { shr, 3, "SHR" },
    { mov_ax_bx_disp, 3, "MOV" }, { mov_ax_sp_disp, 3, "MOV" }, /* 3 bytes: Op + Imm16 Displ */
    { mov_bx_disp_ax, 3, "MOV" }, { mov_sp_disp_ax, 3, "MOV" },
    { ldb_bx_disp, 3, "LDB" }, { stb_bx_disp, 3, "STB" }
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

void vm_stop(VM *vm, const char *reason, int code) {
    if (vm->halted) return;
    vm->halted = true;
    vm->exit_reason = reason;
    vm->exit_code = code;
}

void error(VM *vm, Errorcode e) {
    if (e == SysHlt) {
        vm_stop(vm, "hlt", 0);
        return;
    }
    const char *reason = e == ErrInstr ? "illegal_instruction" :
                         e == ErrSegv ? "segmentation_fault" : "memory_error";
    fprintf(stderr, "%s at IP 0x%04x\n", reason, IP(vm));
    vm->faulted = true;
    vm_stop(vm, reason, 1);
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
        case mov_bx: case mov_cx: case mov_dx: case mov_sp:
        case mov_m_ax: case mov_m_bx: case mov_m_dx:
        case mov_ind_bx_ax:
        case mov_ind_bx_al:
        case ldba:
        case mov_ax_m:
        case mov_al_m:
        case mov_ax_bx_disp:
        case mov_ax_sp_disp:
        case mov_bx_disp_ax:
        case mov_sp_disp_ax:
        case ldb_bx_disp:
        case stb_bx_disp:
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
        case sth: SET_FLAG(vm, FLAG_H); break;
        case clh: CLR_FLAG(vm, FLAG_H); break;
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
static void poll_devices(VM *vm) {
    uint64_t now = platform_ms();
    if (now - vm->last_tick < 16) return;
    vm->last_tick = now;
    mmu_write16(vm, 0x0040, mmu_read16(vm, 0x0040) + 1);
    if (vm->gpu.enabled) gpu_update(vm);
    int key = platform_key(false);
    mmu_write8(vm, 0x0060, key == EOF ? 0 : (uint8_t)key);
}

void vm_begin(VM *vm) {
    vm->halted = false;
    vm->faulted = false;
    vm->exit_reason = "hlt";
    vm->exit_code = 0;
    vm->retired = 0;
    vm->denied_file_calls = 0;
    if (vm->profile) iv_zero(vm->profile, 256 * sizeof(*vm->profile));
    vm->gpu.presents = 0;
    vm->last_tick = platform_ms();
}

void vm_step(VM *vm) {
    uint8_t opcode = mmu_read8(vm, IP(vm));
    int size = map((Opcode)opcode);
    if (!size) { error(vm, ErrInstr); return; }
    IP(vm) += size;
    execinstr_op(vm, opcode);
    if (!vm->faulted) {
        vm->retired++;
        if (vm->profile) vm->profile[opcode]++;
    }
    if (!vm->halted) poll_devices(vm);
}

void execute(VM *vm) {
    vm_begin(vm);
    while (!vm->halted) {
        if (vm->budget_set && vm->retired == vm->max_instr) {
            vm_stop(vm, "max_instr", 0);
            break;
        }
#ifndef INVENTIX_NO_JIT
        if (vm->jit_enabled && !vm->mmu.enabled && !vm->debug_mode && !vm->bp_count) {
            JITContext *ctx = vm->jit_ctx;
            jit_func block = ctx->cache[IP(vm)];
            if (!block) block = jit_compile(vm, IP(vm));
            if (block) {
                block(vm);
                if (!vm->halted) poll_devices(vm);
                continue;
            }
        }
#endif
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
        
        if (vm->halted) break;
        vm_step(vm);
    }
}

/* Initialize subsystem pointers if needed */
void __vm_init_subsystems(VM* vm) {
    vfs_init(vm);
    mmu_init(vm); /* Init MMU */
    /* GPU init is deferred until mode set or explicit enable */
    vm->gpu.enabled = false;
    
    vm->last_tick = platform_ms();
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
