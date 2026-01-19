/* inventix */
#ifndef INVENTIX_H
#define INVENTIX_H

#define _GNU_SOURCE
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

#ifdef _WIN32
#include <conio.h>
#else
/* Linux compat helpers would go here */
#endif

/* Replacement for birchutils definitions */
typedef uint8_t  int8;
typedef uint16_t int16;
typedef uint32_t int32;
typedef uint64_t int64;
typedef uint8_t  byte;

#define NoErr       0x00
#define SysHlt      0x01
#define ErrMem      0x02
#define ErrSegv     0x04
#define ErrInstr    0x08

/* Macros for register access - replacing the $ notation for better portability */
#define AX(vm) ((vm)->c.r.ax)
#define BX(vm) ((vm)->c.r.bx)
#define CX(vm) ((vm)->c.r.cx)
#define DX(vm) ((vm)->c.r.dx)
#define SP(vm) ((vm)->c.r.sp)
#define IP(vm) ((vm)->c.r.ip)
#define FLAGS(vm) ((vm)->c.r.flags)

/* Flag helpers */
#define FLAG_E  0x08 /* Equal */
#define FLAG_G  0x04 /* Greater */
#define FLAG_H  0x02 /* Higher (unsigned >) */
#define FLAG_L  0x01 /* Lower */

#define SET_FLAG(vm, f)   (FLAGS(vm) |= (f))
#define CLR_FLAG(vm, f)   (FLAGS(vm) &= ~(f))
#define IS_FLAG(vm, f)    (!!(FLAGS(vm) & (f)))

typedef unsigned short int Reg;

struct s_registers {
    Reg ax;
    Reg bx;
    Reg cx;
    Reg dx;
    Reg sp;
    Reg ip;
    Reg flags;
};
typedef struct s_registers Registers;

struct s_cpu {
    Registers r;
};
typedef struct s_cpu CPU;

/*
    Instruction Set Architecture for Inventix VM
*/
enum e_opcode {
    nop = 0x01,
    hlt = 0x02,

    /* arithmetic */
    add = 0x03,
    sub = 0x04,
    mul = 0x05, 
    div_op = 0x06, /* 'div' is a standard C function */
    
    /* logic */
    and_op = 0x07, /* 'and' is a C++ keyword */
    or_op = 0x18,  /* 'or' is a C++ keyword */
    xor_op = 0x19, /* 'xor' is a C++ keyword */
    not_op = 0x20, /* 'not' is a C++ keyword */
    
    /* moves */
    mov = 0x08, /* mov ax, imm */
    mov_bx = 0x09,
    mov_cx = 0x0a,
    mov_dx = 0x0b,
    mov_sp = 0x0c,
    mov_m_ax = 0x0d, /* mov [addr], ax */
    mov_m_bx = 0x0e,
    mov_m_dx = 0x0f,    
    /* Indirect stores: [BX] = AX/AL */
    mov_ind_bx_ax = 0x1C,
    mov_ind_bx_al = 0x1D,

    /* Load: AX/AL = [Addr] */
    mov_ax_m = 0x1E,
    mov_al_m = 0x1F,

    /* data */
    push = 0x1a,
    pop = 0x1b,

    /* control flow */
    cmp = 0x30,
    jmp = 0x31,
    je  = 0x32, /* jump equal */
    jne = 0x33, /* jump not equal */
    jg  = 0x34, /* jump greater */
    jl  = 0x35, /* jump lower */
    call = 0x36,
    ret  = 0x37,
    
    /* interrupts */
    int_op = 0x40,

    /* flags (keeping original ones for compatibility/completeness) */
    ste = 0x10,
    cle = 0x11,
    stg = 0x12,
    clg = 0x13,
    sth = 0x14,
    clh = 0x15,
    stl = 0x16,
    cll = 0x17
};
typedef enum e_opcode Opcode;

typedef int16 Args;

/* Instruction map struct */
struct s_instrmap {
    Opcode o;
    int8 s; /* size in bytes */
};
typedef struct s_instrmap IM;

struct s_instruction {
    Opcode o;
    Args a[]; 
};
typedef struct s_instruction Instruction;

typedef unsigned char Errorcode;
typedef int8 Memory[0x10000]; /* 64KB */
typedef int8 Program;

struct s_vm {
    CPU c;
    Memory m;
    int16 b; /* break/boundary line */
    bool debug_mode;
    uint16_t breakpoints[16];
    int bp_count;
};
typedef struct s_vm VM;

/* Function Prototypes */
VM *virtualmachine(void);
void execute(VM *vm);
void debug_interface(VM *vm);
int8 map(Opcode o);
Program *i(Instruction *instr);
Instruction *i0(Opcode op);
Instruction *i1(Opcode op, Args a1);
Instruction *i2(Opcode op, Args a1, Args a2);
Program *create_program(VM *vm, ...);
int assemble(VM *vm, const char *source, uint16_t start_addr);
char* load_file(const char* filename);

/* Internal VM functions shared across modules */
void __mov(VM *vm, Opcode opcode, Args a1);
void __push(VM *vm, Args a1);
void __pop(VM *vm, Args a1);
void __math(VM *vm, Opcode op, Args a1);
void __cmp(VM *vm, Args a1);
void __jmp(VM *vm, Opcode op, Args a1);
void __ret(VM *vm);
void __int(VM *vm, Args a1);
void error(VM* vm, Errorcode e);

/* Utils */
void iv_zero(void *s, size_t n);
void iv_copy(void *dest, const void *src, size_t n);
void iv_printhex(void *ptr, size_t size);

#endif
