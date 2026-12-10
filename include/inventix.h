/* inventix */
#ifndef INVENTIX_H
#define INVENTIX_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

#include <stddef.h> 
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

/* Define MMU Struct here to avoid circular dep with mmu.h */
#define PAGE_SIZE 256
#define PAGE_MASK 0xFF
#define VPN_SHIFT 8
#define VPN_MASK  0xFF
#define MAX_PAGES 256
#define PHYS_MEM_SIZE (1024 * 1024)

typedef struct {
    uint32_t pfn : 20; 
    uint32_t flags : 12;
} PTE;

typedef struct {
    bool enabled;
    PTE page_table[MAX_PAGES]; 
    uint8_t *phys_mem;         
    uint32_t page_fault_addr; 
} MMU;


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
    ldba = 0x21, /* AX = zero-extended byte at [BX] */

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
    
   
    shl = 0x50,
    shr = 0x51,

   
    mov_ax_bx_disp = 0x60, /* MOV AX, [BX + imm16] */
    mov_ax_sp_disp = 0x61, /* MOV AX, [SP + imm16] */
    mov_bx_disp_ax = 0x62, /* MOV [BX + imm16], AX */
    mov_sp_disp_ax = 0x63, /* MOV [SP + imm16], AX */
    ldb_bx_disp = 0x64,    /* LDB AX, [BX + imm16]: zero-extended byte */
    stb_bx_disp = 0x65,    /* STB [BX + imm16], AL */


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
    const char* mn; /* mnemonic */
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


#define MAX_OPEN_FILES 16
#define VFS_ACCESS_DENIED 5
typedef struct {
    FILE *fp;
    bool active;
    char path[256];
    char mode[4];
} FileHandle;


typedef struct Display Display;
#define VIDEO_BASE 0xA000
#define FRAME_WIDTH 64
#define FRAME_HEIGHT 64
#define FRAME_SIZE (FRAME_WIDTH * FRAME_HEIGHT)

typedef struct {
    bool enabled;
    Display *display;
    bool headless;
    FILE *frames;
    uint64_t presents;
} GPU;


struct s_vm {
    CPU c;
   
    MMU mmu;     
    int16 b; /* break/boundary line */
    bool debug_mode;
    bool shell_mode; 
    bool budget_set;
    uint64_t max_instr;
    uint64_t retired;
    uint64_t *profile; /* retirements per opcode byte, NULL unless profiling */
    bool faulted;
    const char *exit_reason;
    int exit_code;
    bool halted;     
    uint16_t breakpoints[16];
    int bp_count;

    /* JIT Subsystem */
    bool jit_enabled;
    void *jit_ctx; 

    
    /* Subsystems */
    bool no_host_fs;
    uint32_t denied_file_calls; /* file interrupts refused by no_host_fs since vm_begin */
    /* Receives guest console output (INT 10h teletype, INT 21h print). When
     * NULL, output goes to stdout along with host messages such as the exit line. */
    void (*console)(struct s_vm *vm, const char *text, size_t length);
    FileHandle files[MAX_OPEN_FILES];
    GPU gpu;

    /* Hardware Timer */
    uint64_t last_tick;
    uint32_t delta_time;
};
typedef struct s_vm VM;

/* Function Prototypes */
VM *virtualmachine(void);
void execute(VM *vm);
/* Resets run state (exit reason, counters) without touching registers or memory. */
void vm_begin(VM *vm);
/* Interprets one instruction at IP; faults and halts are reported through vm->halted. */
void vm_step(VM *vm);
void vm_stop(VM *vm, const char *reason, int code);
/* Debugger */
void debugger_attach(VM *vm);

/* VFS Prototypes */
void vfs_init(VM *vm);
int16_t vfs_open(VM *vm, const char *filename, int mode); /* Mode: 0=Read, 1=Write, 2=RW */
void vfs_close(VM *vm, int16_t handle);
int16_t vfs_read(VM *vm, int16_t handle, uint16_t dest_addr, uint16_t length);
int16_t vfs_write(VM *vm, int16_t handle, uint16_t src_addr, uint16_t length);

/* GPU Prototypes */
void gpu_init(VM *vm);
void gpu_update(VM *vm);
void gpu_present(VM *vm);
void gpu_close(VM *vm);

int8 map(Opcode o);
const char* get_mnemonic(Opcode o); 

Program *i(Instruction *instr);
Instruction *i0(Opcode op);
Instruction *i1(Opcode op, Args a1);
Instruction *i2(Opcode op, Args a1, Args a2);
Program *create_program(VM *vm, ...);
int assemble(VM *vm, const char *source, uint16_t start_addr);
/* Like assemble, but reports the failing line through error_line instead of stderr. */
int assemble_quiet(VM *vm, const char *source, uint16_t start_addr, int *error_line);
char* load_file(const char* filename);

/* Internal VM functions shared across modules */
void __mov(VM *vm, Opcode opcode, Args a1);
void __push(VM *vm, Args a1);
void __pop(VM *vm, Args a1);
void __math(VM *vm, Opcode op, Args a1);
void __cmp(VM *vm, Args a1);
void __jmp(VM *vm, Opcode op, Args a1);
void __ret(VM *vm);
void __int(VM *vm, Args a1); // needs to be forward declared or in header properly if used by jit?
void error(VM* vm, Errorcode e);
int8 map(Opcode o); /* Need map exposed for JIT */

/* Utils */
void iv_zero(void *s, size_t n);
void iv_copy(void *dest, const void *src, size_t n);
void iv_printhex(void *ptr, size_t size);

void shell_repl(VM *vm);
void __vm_init_subsystems(VM *vm);
void print_regs(VM *vm);

#endif
