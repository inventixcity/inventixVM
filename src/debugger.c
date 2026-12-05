#include "../include/inventix.h"
#include "../include/mmu.h"

/* Helper to disassemble one line of code */
static int disassemble_at(VM *vm, uint16_t addr, char *buffer) {
    uint8_t op = mmu_read8(vm, addr);
    int size = map(op);
    const char* mn = get_mnemonic(op);
    
    if (size == 0) {
        sprintf(buffer, "DB 0x%02X", op);
        return 1; 
    }
    
    if (size == 1) {
       sprintf(buffer, "%s", mn);
    } 
    else if (size == 3) {
        uint16_t arg = mmu_read16(vm, addr + 1);
        /* Simple heuristic for registers vs Imm */
        /* Currently instructions are encoded Op | Imm16. */
        /* But 'MOV AX, BX' is a specific 1-byte Op in C? */
        /* No, my instruction set has 0x09 for MOV BX, Imm ? */
        /* Let's verify mapping in vm.c: */
        /* {mov, 3, "MOV"} -> 0x08. MOV AX, Imm */
        /* {0x09, 3, "MOV"} -> MOV BX, Imm */
        /* so all 3-byte ops take an Immediate. */
        
        char op_detail[32];
        
        switch(op) {
            case 0x08: sprintf(op_detail, "AX, 0x%04X", arg); break;
            case 0x09: sprintf(op_detail, "BX, 0x%04X", arg); break;
            case 0x0a: sprintf(op_detail, "CX, 0x%04X", arg); break;
            case 0x0b: sprintf(op_detail, "DX, 0x%04X", arg); break;
            case 0x0c: sprintf(op_detail, "SP, 0x%04X", arg); break;
            
            case 0x0d: sprintf(op_detail, "[0x%04X], AX", arg); break;
            case 0x0e: sprintf(op_detail, "[0x%04X], BX", arg); break;
            case 0x0f: sprintf(op_detail, "[0x%04X], DX", arg); break;
            
            case 0x1E: sprintf(op_detail, "AX, [0x%04X]", arg); break;
            case 0x1F: sprintf(op_detail, "AL, [0x%04X]", arg); break;

            case 0x60: sprintf(op_detail, "AX, [BX + %d]", arg); break;
            case 0x61: sprintf(op_detail, "AX, [SP + %d]", arg); break;
            case 0x62: sprintf(op_detail, "[BX + %d], AX", arg); break;
            case 0x63: sprintf(op_detail, "[SP + %d], AX", arg); break;
            case ldb_bx_disp: sprintf(op_detail, "AX, [BX + %d]", arg); break;
            case stb_bx_disp: sprintf(op_detail, "[BX + %d], AL", arg); break;

            case 0x50: sprintf(op_detail, "AX, %d", arg); break; /* SHL */
            case 0x51: sprintf(op_detail, "AX, %d", arg); break; /* SHR */
            
            case push:
               /* PUSH logic: 0=AX, 1=BX etc */
               /* But 'push' opcode (0x10) map size is 3? */
               /* instructions.c: __push(vm, a1). switch(a1)... */
               if (arg == 0) strcpy(op_detail, "AX");
               else if (arg == 1) strcpy(op_detail, "BX");
               else if (arg == 2) strcpy(op_detail, "CX");
               else if (arg == 3) strcpy(op_detail, "DX");
               else sprintf(op_detail, "0x%04X", arg);
               break;
               
            case pop:
               if (arg == 0) strcpy(op_detail, "AX");
               else if (arg == 1) strcpy(op_detail, "BX");
               else if (arg == 2) strcpy(op_detail, "CX");
               else if (arg == 3) strcpy(op_detail, "DX");
               else strcpy(op_detail, "?");
               break;
               
            default:
                sprintf(op_detail, "0x%04X", arg);
                break;
        }
        
        sprintf(buffer, "%-4s %s", mn, op_detail);
    }
    
    return size;
}

void print_regs(VM *vm) {
    printf( "\n  AX: %04X  BX: %04X  CX: %04X  DX: %04X\n", AX(vm), BX(vm), CX(vm), DX(vm));
    printf( "  SP: %04X  IP: %04X\n", SP(vm), IP(vm));
    printf( "  FLAGS: %c%c%c%c\n", 
            IS_FLAG(vm, FLAG_E) ? 'E':'.',
            IS_FLAG(vm, FLAG_G) ? 'G':'.',
            IS_FLAG(vm, FLAG_L) ? 'L':'.',
            IS_FLAG(vm, FLAG_H) ? 'H':'.');
}

void print_context(VM *vm) {
    printf("----------------------------------------------------------------\n");
    print_regs(vm);
    printf("----------------------------------------------------------------\n");
    
    uint16_t addr = IP(vm);
    char buf[64];
    
    /* Disassemble 4 instructions */
    for(int i=0; i<4; i++) {
        char marker = (i==0) ? '>' : ' ';
        int sz = disassemble_at(vm, addr, buf);
        printf(" %c %04X: %s\n", marker, addr, buf);
        addr += sz;
        if (addr >= 0xFFFF) break; 
    }
    printf("----------------------------------------------------------------\n");
}

void debugger_attach(VM *vm) {
    char buf[128];
    static int printed = 0;
    
    if (!printed) {
        printf("Inventix Professional Debugger v1.0\n");
        printed = 1;
    }

    print_context(vm);
    
    printf("(dbg) ");
    while (fgets(buf, sizeof(buf), stdin)) {
        buf[strcspn(buf, "\n")] = 0;
        if (strlen(buf) == 0) {
            /* Repeat previous command? Or just repaint? */
            /* Repaint context is useful */
            print_context(vm);
            printf("(dbg) ");
            continue;
        }
        
        char *cmd = strtok(buf, " ");
        
        if (strcmp(cmd, "s") == 0 || strcmp(cmd, "step") == 0 || strcmp(cmd, "si") == 0) {
            vm->debug_mode = true; 
            return;
        }
        else if (strcmp(cmd, "n") == 0 || strcmp(cmd, "next") == 0) {
            /* TODO: Step over logic implementation needed */
            vm->debug_mode = true;
            return;
        }
        else if (strcmp(cmd, "c") == 0 || strcmp(cmd, "cont") == 0 || strcmp(cmd, "continue") == 0) {
            vm->debug_mode = false;
            return;
        }
        else if (strcmp(cmd, "q") == 0 || strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
            vm_stop(vm, "debugger_quit", 0);
            return;
        }
        else if (strcmp(cmd, "h") == 0 || strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
            printf("Commands:\n");
            printf("  s, si, step       : Step one instruction\n");
            printf("  n, next           : Next instruction (currently steps)\n");
            printf("  c, cont, continue : Continue execution\n");
            printf("  q, quit, exit     : Exit debugger\n");
            printf("  m, mem <addr>     : Dump memory at hex address\n");
            printf("  b, break <addr>   : Set breakpoint at hex address\n");
            printf("  l                 : List breakpoints\n");
        }
        else if (strcmp(cmd, "m") == 0 || strcmp(cmd, "mem") == 0) {
            char *arg = strtok(NULL, " ");
            if (arg) {
                int addr = strtol(arg, NULL, 16);
                printf("Dump %04x:\n", addr);
                for (int r=0; r<4; r++) { /* 4 rows of 16 bytes */
                    printf("  %04X: ", addr);
                    for(int i=0; i<16; i++) {
                        printf("%02X ", mmu_read8(vm, (uint16_t)(addr+i)));
                    }
                    /* ASCII dump */
                    printf("| ");
                    for(int i=0; i<16; i++) {
                        char c = (char)mmu_read8(vm, (uint16_t)(addr+i));
                        if (c < 32 || c > 126) c = '.';
                        printf("%c", c);
                    }
                    printf("\n");
                    addr += 16;
                }
            }
        }
        else if (strcmp(cmd, "b") == 0 || strcmp(cmd, "break") == 0) {
             char *arg = strtok(NULL, " ");
             if (arg) {
                 int addr = strtol(arg, NULL, 16);
                 if (vm->bp_count < 16) {
                     vm->breakpoints[vm->bp_count++] = addr;
                     printf("Breakpoint set at %04X\n", addr);
                 }
             }
        }
        else if (strcmp(cmd, "l") == 0) {
            for(int i=0; i<vm->bp_count; i++) printf("BP: %04X\n", vm->breakpoints[i]);
        }
        else {
            printf("Unknown command. Type 'help' for list.\n");
        }
        
        printf("(dbg) ");
    }
}
