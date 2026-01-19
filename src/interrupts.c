#include "../include/inventix.h"

/* Interrupts */
void __int(VM *vm, Args a1) {
    /* a1 is interrupt number */
    switch(a1) {
        case 0x10: /* Video Services */
            if ((AX(vm) >> 8) == 0x0E) { /* AH = 0x0E: Teletype output */
                putchar((char)(AX(vm) & 0xFF));
                fflush(stdout);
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
            if ((AX(vm) >> 8) == 0x09) { /* AH = 0x09: Print string 0-terminated at DX */
                uint16_t addr = DX(vm);
                char c;
                /* Changed to 0-termination for C-style strings used in shell */
                while ((c = (char)vm->m[addr++]) != 0) {
                    if (c == '$') continue; /* Optional: Ignor '$' if we want to support legacy mixed? No, strictly 0 now. */
                    putchar(c);
                }
                fflush(stdout);
            } else if ((AX(vm) >> 8) == 0x4C) { /* AH = 0x4C: Exit with AL */
                printf("\nProgram exited with code %d\n", AX(vm) & 0xFF);
                exit(AX(vm) & 0xFF);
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
                char *src = (char*)&vm->m[DX(vm)];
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
