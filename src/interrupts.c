#include "../include/inventix.h"
#include "../include/mmu.h"

/* Interrupts */
void __int(VM *vm, Args a1) {
    /* a1 is interrupt number */
    switch(a1) {
        case 0x10: /* Video Services */
            {
                uint8_t ah = (AX(vm) >> 8);
                uint8_t al = (AX(vm) & 0xFF);
                
                if (ah == 0x0E) { /* AH = 0x0E: Teletype output */
                    putchar((char)al);
                    fflush(stdout);
                }
                else if (ah == 0x00) { /* AH = 0x00: Set Video Mode */
                    if (al == 0x13) { /* Mode 13h: 320x200 (Mapped to 64x64 scaled for now) */
                        /* Example: Initialize 64x64 window scaled 4x */
                        if (!vm->gpu.enabled) {
                            gpu_init(vm, 64, 64, 8);
                        }
                    } 
                    else if (al == 0x03) { /* Text Mode (Close Graphics) */
                        if (vm->gpu.enabled) {
                            gpu_close(vm);
                        }
                    }
                }
            }
            break;
            
        case 0x16: /* Keyboard Services */
            /* AH = 00h: Read Char */
            if ((AX(vm) >> 8) == 0x00) {
                #ifdef _WIN32
                int c = _getch();
                if (c == 3) { /* Ctrl+C */
                    printf("\n[Terminated]\n");
                    exit(0);
                }
                /* Handle Enter key mapping if needed (Windows returns \r (13)) */
                /* AL = ASCII Char */
                AX(vm) = (AX(vm) & 0xFF00) | (c & 0xFF);
                #else
                int c = getchar();
                AX(vm) = (AX(vm) & 0xFF00) | (c & 0xFF);
                #endif
            }
            break;

        case 0x21: /* DOS Services */
            {
                uint8_t ah = (AX(vm) >> 8);
                uint8_t al = (AX(vm) & 0xFF);
                
                if (ah == 0x09) { /* AH = 0x09: Print string 0-terminated at DX */
                    uint16_t addr = DX(vm);
                    char c;
                    while ((c = (char)mmu_read8(vm, addr++)) != 0) {
                        putchar(c);
                    }
                    fflush(stdout);
                } 
                else if (ah == 0x4C) { /* AH = 0x4C: Exit with AL */
                    printf("\nProgram exited with code %d\n", al);
                    gpu_close(vm); /* Ensure window closed */
                    exit(al);
                }
                /* --- VFS Calls --- */
                else if (ah == 0x3D) { /* Open File. DS:DX=Filename (ASCIIZ), AL=Mode */
                    /* Mode: 0=Read, 1=Write, 2=RW */
                    char fname[256];
                    uint16_t ptr = DX(vm);
                    int i = 0;
                    while(i < 255) {
                        char c = (char)mmu_read8(vm, ptr++);
                        fname[i++] = c;
                        if (c == 0) break;
                    }
                    fname[i] = 0;

                    int16_t handle = vfs_open(vm, fname, al);
                    
                    if (handle < 0) {
                        SET_FLAG(vm, FLAG_E); /* Error flag? Standard DOS sets Carry Flag. We use E for now. */
                        /* Actually DOS returns error in AX. User should check AX. */
                        AX(vm) = (uint16_t)(-handle); /* Error code */
                    } else {
                        CLR_FLAG(vm, FLAG_E);
                        AX(vm) = (uint16_t)handle;
                    }
                }
                else if (ah == 0x3E) { /* Close File. BX=Handle */
                    vfs_close(vm, (int16_t)BX(vm));
                    /* No return */
                }
                else if (ah == 0x3F) { /* Read File. BX=Handle, CX=Count, DX=Buffer */
                    int16_t bytes = vfs_read(vm, (int16_t)BX(vm), DX(vm), CX(vm));
                    AX(vm) = bytes;
                }
                else if (ah == 0x40) { /* Write File. BX=Handle, CX=Count, DX=Buffer */
                    int16_t bytes = vfs_write(vm, (int16_t)BX(vm), DX(vm), CX(vm));
                    AX(vm) = bytes;
                }
            }
            break;
            
        case 0xFF: /* Host Service: JIT Assembler */
            /* 
               DX = Address of Source (0-terminated)
               BX = Access Mode (0=Assemble to IP, 1=Execute immediately?)
               Let's say it assembles to current free space or just prints for now?
               Better: Assemble source at DX to address specified in CX.
            */
            {
                char src[4096];
                uint16_t ptr = DX(vm);
                int i = 0;
                while(i < 4095) {
                    char c = (char)mmu_read8(vm, ptr++);
                    src[i++] = c;
                    if (c == 0) break;
                }
                src[i] = 0;

                uint16_t target = CX(vm);
                /* Call assembler */
                /* Returns number of bytes written */
                AX(vm) = assemble(vm, src, target); 
            }
            break;

        default:
            fprintf(stderr, "Unhandled Interrupt: 0x%02x\n", a1);
            break;
    }
}
