#include "../include/inventix.h"
#include "../include/mmu.h"
#include <strings.h>

typedef struct {
    char name[32];
    uint16_t addr;
} Label;

int parse_arg(const char *arg, int16_t *val, Label *labels, int label_count) {
    if (!arg) return 0;
    
    if (strcasecmp(arg, "AX") == 0) { *val = 0x00; return 1; } 
    if (strcasecmp(arg, "BX") == 0) { *val = 0x01; return 1; }
    if (strcasecmp(arg, "CX") == 0) { *val = 0x02; return 1; }
    if (strcasecmp(arg, "DX") == 0) { *val = 0x03; return 1; }
    
    if (strstr(arg, "0x") || strstr(arg, "0X")) {
        *val = (int16_t)strtol(arg, NULL, 16);
        return 2; 
    }
    
    if (arg[0] >= '0' && arg[0] <= '9') {
        *val = (int16_t)atoi(arg);
        return 2;
    }
    
    /* Syntax: 'c' for char literals */
    if (arg[0] == '\'' && arg[2] == '\'') {
        *val = (int16_t)arg[1];
        return 2;
    }

    for (int i = 0; i < label_count; i++) {
        if (strcmp(labels[i].name, arg) == 0) {
            *val = labels[i].addr;
            return 2;
        }
    }
    
    return 0; 
}

Opcode get_opcode(const char *mnemonic) {
    if (strcasecmp(mnemonic, "NOP") == 0) return nop;
    if (strcasecmp(mnemonic, "HLT") == 0) return hlt;
    if (strcasecmp(mnemonic, "MOV") == 0) return mov;
    if (strcasecmp(mnemonic, "ADD") == 0) return add;
    if (strcasecmp(mnemonic, "SUB") == 0) return sub;
    if (strcasecmp(mnemonic, "MUL") == 0) return mul;
    if (strcasecmp(mnemonic, "DIV") == 0) return div_op;
    if (strcasecmp(mnemonic, "AND") == 0) return and_op;
    if (strcasecmp(mnemonic, "OR") == 0)  return or_op;
    if (strcasecmp(mnemonic, "XOR") == 0) return xor_op;
    if (strcasecmp(mnemonic, "NOT") == 0) return not_op;
    if (strcasecmp(mnemonic, "PUSH") == 0) return push;
    if (strcasecmp(mnemonic, "POP") == 0) return pop;
    if (strcasecmp(mnemonic, "CMP") == 0) return cmp;
    if (strcasecmp(mnemonic, "JMP") == 0) return jmp;
    if (strcasecmp(mnemonic, "JE") == 0) return je;
    if (strcasecmp(mnemonic, "JNE") == 0) return jne;
    if (strcasecmp(mnemonic, "JG") == 0) return jg;
    if (strcasecmp(mnemonic, "JL") == 0) return jl;
    if (strcasecmp(mnemonic, "CALL") == 0) return call;
    if (strcasecmp(mnemonic, "RET") == 0) return ret;
    if (strcasecmp(mnemonic, "INT") == 0) return int_op;
    if (strcasecmp(mnemonic, "SHL") == 0) return shl;
    if (strcasecmp(mnemonic, "SHR") == 0) return shr;
    
    /* Extended ops */
    if (strcasecmp(mnemonic, "STBA") == 0) return (Opcode)0x1D; /* Store Byte [BX] = AL */
    
    return 0;
}

int parse_db(char *args, VM *vm, uint16_t *addr) {
    /* Parse: "String", 0x0A, 0 */
    /* If vm is NULL, just count bytes into *addr */
    
    char *p = args;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (*p == 0) break;
        
        if (*p == '"') {
            /* String literal */
            p++;
            while (*p && *p != '"') {
                if (vm) mmu_write8(vm, *addr, *p);
                (*addr)++;
                p++;
            }
            if (*p == '"') p++;
        } else {
            /* Number */
            char *end;
            long val = strtol(p, &end, 0);
            if (end == p) { p++; continue; } /* skip garbage */
            
            if (vm) mmu_write8(vm, *addr, (uint8_t)val);
            (*addr)++;
            p = end;
        }
    }
    return 0;
}

int assemble(VM *vm, const char *source, uint16_t start_addr) {
    char *src_copy = strdup(source);
    char *p1_src = strdup(source);
    
    char *line;
    Label labels[128];
    int label_count = 0;
    uint16_t current_addr = start_addr;
    
    char *ctx = NULL;
    char *p = p1_src;
    while (*p) { if (*p == '\r') *p = ' '; p++; }
    
    /* Pass 1: Labels & Sizes */
    line = strtok_r(p1_src, "\n", &ctx);
    while (line) {
        /* Skip leading whitespace */
        while(*line == ' ' || *line == '\t') line++;
        
        /* Skip comments/empty */
        if (*line == 0 || *line == ';') { 
            line = strtok_r(NULL, "\n", &ctx); 
            continue; 
        }
        
        /* Parse Label if any */
        char *colon = strchr(line, ':');
        if (colon) {
            *colon = 0;
            strncpy(labels[label_count].name, line, 31);
            labels[label_count].addr = current_addr;
            label_count++;
            
            line = colon + 1; /* Continue parsing after label */
            while(*line == ' ' || *line == '\t') line++;
            if (*line == 0) { 
                line = strtok_r(NULL, "\n", &ctx); 
                continue; 
            }
        }
        
        /* Extract Mnemonic */
        char mnim[32] = {0};
        int n = 0;
        /* %s stops at space/tab */
        sscanf(line, "%s%n", mnim, &n);
        char *args = line + n; /* Ptr to rest of line */
        
        Opcode op = get_opcode(mnim);
        
        if (op) {
            current_addr += map(op);
        } else if (strcasecmp(mnim, "STBA") == 0) {
            current_addr += 1;
        } else if (strcasecmp(mnim, "DB") == 0) {
            parse_db(args, NULL, &current_addr);
        }
        
        line = strtok_r(NULL, "\n", &ctx);
    }
    free(p1_src);
    
    /* Pass 2: Code Generation */
    current_addr = start_addr;
    ctx = NULL;
    p = src_copy;
    while (*p) { if (*p == '\r') *p = ' '; p++; }

    line = strtok_r(src_copy, "\n", &ctx);
    
    while (line) {
         while(*line == ' ' || *line == '\t') line++;
         if (*line == 0 || *line == ';') { line = strtok_r(NULL, "\n", &ctx); continue; }
         
         char *colon = strchr(line, ':');
         if (colon) line = colon + 1;
         while(*line == ' ' || *line == '\t') line++;
         if (*line == 0) { line = strtok_r(NULL, "\n", &ctx); continue; }
         
         char mnim[32] = {0};
         int n = 0;
         sscanf(line, "%s%n", mnim, &n);
         char *args = line + n;
         
        
         Opcode op = get_opcode(mnim);
         int size = map(op);
         
         if (op) {
             mmu_write8(vm, current_addr, op);
             
             if (size >= 3) {
                 /* We need to tokenize 'args' manually now because we didn't use strtok on 'line' yet */
                 char *arg_ctx = NULL;
                 char *args_cp = strdup(args); /* Copy for tokenization */
                 char *token = strtok_r(args_cp, " ,\t", &arg_ctx);
                 
                 int16_t arg1 = 0;
                 if (op == add || op == sub || op == mul || op == div_op || 
                     op == and_op || op == or_op || op == xor_op || op == cmp ||
                     op == shl || op == shr) {
                     if (token && strcasecmp(token, "AX") == 0) {
                         token = strtok_r(NULL, " ,\t", &arg_ctx);
                     }
                 }

                 if (op == mov) {
                     char *arg1_str = token;
                     char *arg2_str = strtok_r(NULL, " ,\t", &arg_ctx);
                     
                     bool arg1_is_bracket = (arg1_str && arg1_str[0] == '[');
                     bool arg2_is_bracket = (arg2_str && arg2_str[0] == '[');
                     
                     // Clean brackets for parsing
                     if (arg1_is_bracket) {
                         char *c = strchr(arg1_str, ']'); if(c) *c=0; arg1_str++;
                     }
                     if (arg2_is_bracket) {
                         char *c = strchr(arg2_str, ']'); if(c) *c=0; arg2_str++;
                     }

                     /* Default: MOV AX, Imm (0x08) */
                     op = (Opcode)0x08; 
                     
                     if (arg1_str && strcasecmp(arg1_str, "AX") == 0) {
                         if (arg2_is_bracket) {
                             /* Check for [Base + Disp] style in arg2 */
                             char *plus = strchr(arg2_str, '+');
                             if (plus) {
                                 *plus = 0;
                                 char *base = arg2_str;
                                 char *disp = plus + 1;
                                 if (strcasecmp(base, "BX") == 0) {
                                     op = (Opcode)mov_ax_bx_disp;
                                     arg2_str = disp; /* Arg is now the displacement */
                                 } else if (strcasecmp(base, "SP") == 0) {
                                     op = (Opcode)mov_ax_sp_disp;
                                     arg2_str = disp;
                                 }
                             } else {
                                 op = (Opcode)0x1E; /* MOV AX, [Addr] */
                             }
                         }
                         else op = (Opcode)0x08; /* MOV AX, Imm */
                     }
                     else if (arg1_str && strcasecmp(arg1_str, "BX") == 0) op = (Opcode)0x09;
                     else if (arg1_str && strcasecmp(arg1_str, "CX") == 0) op = (Opcode)0x0a;
                     else if (arg1_str && strcasecmp(arg1_str, "DX") == 0) op = (Opcode)0x0b;
                     /* Store: MOV [Addr], AX or [Base+Disp], AX */
                     else if (arg1_is_bracket) {
                         /* Check for [Base + Disp] in arg1 */
                         char *plus = strchr(arg1_str, '+');
                         bool is_indexed = false;
                         
                         if (plus) {
                             *plus = 0;
                             char *base = arg1_str;
                             char *disp = plus + 1;
                             if (strcasecmp(base, "BX") == 0) {
                                 op = (Opcode)mov_bx_disp_ax;
                                 arg1_str = disp;
                                 is_indexed = true;
                             } else if (strcasecmp(base, "SP") == 0) {
                                 op = (Opcode)mov_sp_disp_ax;
                                 arg1_str = disp;
                                 is_indexed = true;
                             }
                         }

                         if (!is_indexed) {
                             if (arg2_str && strcasecmp(arg2_str, "AX") == 0) op = (Opcode)0x0D;
                             else if (arg2_str && strcasecmp(arg2_str, "BX") == 0) op = (Opcode)0x0E;
                             else if (arg2_str && strcasecmp(arg2_str, "DX") == 0) op = (Opcode)0x0F;
                         }
                     }

                     mmu_write8(vm, current_addr, op);
                     
                     char *target_arg_str = NULL;
                     if (op >= 0x08 && op <= 0x0C) target_arg_str = arg2_str; /* Imm */
                     else if (op >= 0x0D && op <= 0x0F) target_arg_str = arg1_str; /* Addr */
                     else if (op == 0x1E) target_arg_str = arg2_str; /* Addr */
                     
                     /* Extended Addressing Modes */
                     else if (op == mov_ax_bx_disp || op == mov_ax_sp_disp) target_arg_str = arg2_str;
                     else if (op == mov_bx_disp_ax || op == mov_sp_disp_ax) target_arg_str = arg1_str;

                     parse_arg(target_arg_str, &arg1, labels, label_count);
                     mmu_write16(vm, current_addr + 1, arg1);
                     
                     
                 }
                 else {
                     /* Generic handling for non-MOV */
                     parse_arg(token, &arg1, labels, label_count);
                     mmu_write16(vm, current_addr + 1, arg1);
                     
                     if (size >= 5) {
                         token = strtok_r(NULL, " ,\t", &arg_ctx);
                         int16_t arg2 = 0;
                         parse_arg(token, &arg2, labels, label_count);
                         mmu_write16(vm, current_addr + 3, arg2);
                     }
                 }
                 free(args_cp); /* Always free args_cp */

             }
             
             current_addr += size;
         } else if (strcasecmp(mnim, "STBA") == 0) {
             mmu_write8(vm, current_addr++, 0x1D);
         } else if (strcasecmp(mnim, "DB") == 0) {
             parse_db(args, vm, &current_addr);
         }
         
         line = strtok_r(NULL, "\n", &ctx);
    }
    
    vm->b = (vm->b > current_addr) ? vm->b : current_addr + 1;
    free(src_copy);
    return current_addr - start_addr;
}
