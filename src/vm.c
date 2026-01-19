#include "../include/inventix.h"

/* Opcode Map */
static IM instrmap[] = {
    { nop, 1 },
    { hlt, 1 },
    { add, 3 }, { sub, 3 }, { mul, 3 }, { div_op, 3 },
    { and_op, 3 }, { or_op, 3 }, { xor_op, 3 }, { not_op, 1 },
    { mov, 3 },
       {0x09,3},{0x0a,3},{0x0b,3},{0x0c,3},
       {0x0d,3},{0x0e,3},{0x0f,3},
       {0x1C, 1}, {0x1D, 1}, /* Indirect Stores. 0x1C uses AX (arg implicit) */
       /* Wait, 0x1C is MOV [BX], AX. No args. Opcode is 1 byte? */
       /* Instructions.c checks __mov(vm, 0x1C, a1). */
       /* __mov uses BX(vm). Does it use a1? No. */
       /* So size of 0x1C should be 1? */
       /* Assembler handles STBA (0x1D) as size 1. */
       /* Assembler logic for MOV logic doesn't support 0x1C yet? */
       /* But I added 0x1E (Load) which takes Addr (arg1). Size 3. */
       {0x1E, 3}, {0x1F, 3}, /* Load AX/AL from [Addr] */
       
    { ste, 1 }, { stg, 1 }, { stl, 1 }, { sth, 1 },
    { cle, 1 }, { clg, 1 }, { cll, 1 }, { clh, 1 },
    { push, 3 }, { pop, 3 },
    { cmp, 3 }, { jmp, 3 }, { je, 3 }, { jne, 3 }, { jg, 3 }, { jl, 3 },
    { call, 3 }, { ret, 1 },
    { int_op, 3 } 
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
            exitcode = 0;
            break;
        case ErrMem:
             fprintf(stderr, "VM Memory Error\n");
             break;
    }
    if (vm) free(vm);
    exit(exitcode);
}

void execinstr(VM* vm, Program *p) {
    Args a1 = 0;
    int size = map((Opcode)*p);

    if (size >= 3) {
        a1 = (int16)(((uint8_t)p[2] << 8) | (uint8_t)p[1]);
    }

    Opcode op = (Opcode)*p;

    switch (op) {
        case nop: break;
        case hlt: error(vm, SysHlt); break;
        case mov:
        case mov_bx ... mov_m_dx:
        case mov_ind_bx_ax:
        case mov_ind_bx_al:
        case mov_ax_m:
        case mov_al_m:
            __mov(vm, op, a1);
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

void execute(VM *vm) {
    Program *pp;
    int size;
    
    pp = (Program *)&vm->m[IP(vm)];

    while(1) {
        if ((uint8_t*)pp >= (uint8_t*)vm->m + 0xffff) error(vm, ErrSegv);
        
        size = map((Opcode)*pp);
        if (size == 0) error(vm, ErrInstr); 

        IP(vm) += size;
        int16 old_ip = IP(vm) - size; 
        
        execinstr(vm, pp);
        
        if (IP(vm) != old_ip + size) {
             pp = (Program*)&vm->m[IP(vm)];
        } else {
             pp += size;
        }
    }
}

VM *virtualmachine() {
    VM *p = (VM *)malloc(sizeof(VM));
    if (!p) {
        errno = ErrMem;
        return NULL;
    }
    iv_zero(p, sizeof(VM));
    p->c.r.sp = 0xfffe; 
    return p;
}
