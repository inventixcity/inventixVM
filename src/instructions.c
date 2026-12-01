#include "../include/inventix.h"
#include "../include/mmu.h"

static bool push_word(VM *vm, uint16_t val) {
    if (SP(vm) < 2) {
        error(vm, ErrInstr);
        return false;
    }
    mmu_write16(vm, SP(vm) - 2, val);
    if (vm->faulted) return false;
    SP(vm) -= 2;
    return true;
}

void __push(VM *vm, Args a1) {
    int16 val;
    switch (a1) {
        case 0x00: val = AX(vm); break;
        case 0x01: val = BX(vm); break;
        case 0x02: val = CX(vm); break;
        case 0x03: val = DX(vm); break;
        default:   val = a1; break; // Immediate push
    }
    
    push_word(vm, val);
}

void __pop(VM *vm, Args a1) {
    if (SP(vm) > 0xfffd) { error(vm, ErrInstr); return; } // underflow
    
    int16 val = mmu_read16(vm, SP(vm));
    if (vm->faulted) return;
    SP(vm) += 2;

    switch (a1) {
        case 0x00: AX(vm) = val; break;
        case 0x01: BX(vm) = val; break;
        case 0x02: CX(vm) = val; break;
        case 0x03: DX(vm) = val; break;
        default: break; // Pop and discard
    }
}

void __mov(VM *vm, Opcode opcode, Args a1) {
    switch (opcode) {
        case mov: AX(vm) = a1; break;
        case mov_bx: BX(vm) = a1; break;
        case mov_cx: CX(vm) = a1; break;
        case mov_dx: DX(vm) = a1; break;
        case mov_sp: SP(vm) = a1; break;
        case mov_m_ax: 
            mmu_write16(vm, (uint16_t)a1, AX(vm)); 
            break;
        case mov_m_bx: mmu_write16(vm, (uint16_t)a1, BX(vm)); break;
        case mov_m_dx: mmu_write16(vm, (uint16_t)a1, DX(vm)); break;
        
        /* Indirect Stores: MOV [Reg], AX */
        /* We need new opcodes or reuse. Let's define:
           0x1C: MOV [BX], AX
           0x1D: MOV [BX], AL (Byte)
        */
        case 0x1C: 
            mmu_write16(vm, BX(vm), AX(vm)); 
            break;
        case 0x1D:
            mmu_write8(vm, BX(vm), (uint8_t)(AX(vm) & 0xFF));
            break;

        case ldba:
            AX(vm) = mmu_read8(vm, BX(vm));
            break;
        case mov_ax_m:
            AX(vm) = mmu_read16(vm, (uint16_t)a1);
            break;
        case mov_al_m:
            AX(vm) = (AX(vm) & 0xFF00) | mmu_read8(vm, (uint16_t)a1);
            break;
            
        case mov_ax_bx_disp:
            /* MOV AX, [BX + a1] */
            AX(vm) = mmu_read16(vm, (uint16_t)(BX(vm) + a1));
            break;
        case mov_ax_sp_disp:
            /* MOV AX, [SP + a1] */
            AX(vm) = mmu_read16(vm, (uint16_t)(SP(vm) + a1));
            break;
        case mov_bx_disp_ax:
            /* MOV [BX + a1], AX */
            mmu_write16(vm, (uint16_t)(BX(vm) + a1), AX(vm));
            break;
        case mov_sp_disp_ax:
            /* MOV [SP + a1], AX */
            mmu_write16(vm, (uint16_t)(SP(vm) + a1), AX(vm));
            break;
        case ldb_bx_disp:
            /* Like LDBA, this leaves the flags alone. */
            AX(vm) = mmu_read8(vm, (uint16_t)(BX(vm) + a1));
            break;
        case stb_bx_disp:
            mmu_write8(vm, (uint16_t)(BX(vm) + a1), (uint8_t)(AX(vm) & 0xFF));
            break;
            
        default: error(vm, ErrInstr); break;
    }
}

void __math(VM *vm, Opcode op, Args a1) {
    switch(op) {
        case add: AX(vm) += a1; break;
        case sub: AX(vm) -= a1; break;
        case mul: AX(vm) = (uint16_t)((uint32_t)AX(vm) * a1); break;
        case div_op: if(a1!=0) AX(vm) /= a1; else error(vm, ErrInstr); break; 
        case and_op: AX(vm) &= a1; break;
        case or_op:  AX(vm) |= a1; break;
        case xor_op: AX(vm) ^= a1; break;
        case not_op: AX(vm) = ~AX(vm); break;
        case shl: AX(vm) = a1 < 16 ? (uint16_t)((uint32_t)AX(vm) << a1) : 0; break;
        case shr: AX(vm) = a1 < 16 ? AX(vm) >> a1 : 0; break;
        default: break;
    }
    
    if (AX(vm) == 0) SET_FLAG(vm, FLAG_E); else CLR_FLAG(vm, FLAG_E);
}

void __cmp(VM *vm, Args a1) {
     int res = (int)(int16_t)AX(vm) - (int)(int16_t)a1;
     if (res == 0) SET_FLAG(vm, FLAG_E); else CLR_FLAG(vm, FLAG_E);
     if (res > 0)  SET_FLAG(vm, FLAG_G); else CLR_FLAG(vm, FLAG_G);
     if (res < 0)  SET_FLAG(vm, FLAG_L); else CLR_FLAG(vm, FLAG_L);
}

void __jmp(VM *vm, Opcode op, Args a1) {
    bool jump = false;
    switch(op) {
        case jmp: jump = true; break;
        case je:  jump = IS_FLAG(vm, FLAG_E); break;
        case jne: jump = !IS_FLAG(vm, FLAG_E); break;
        case jg:  jump = IS_FLAG(vm, FLAG_G); break;
        case jl:  jump = IS_FLAG(vm, FLAG_L); break;
        case call:
            jump = push_word(vm, IP(vm));
            break;
        default: break;
    }
    
    if (jump) IP(vm) = a1;
}

void __ret(VM *vm) {
    if (SP(vm) > 0xfffd) { error(vm, ErrInstr); return; } 
    int16 val = mmu_read16(vm, SP(vm));
    if (vm->faulted) return;
    SP(vm) += 2;
    IP(vm) = val;
}
