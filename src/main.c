#include "../include/inventix.h"

int main(int argc, char *argv[]) {
    VM *vm = virtualmachine();
    
    if (argc < 2) {
        printf("No input file provided. Loading shell.asm...\n");
        char *buffer = load_file("shell.asm");
        if (buffer) {
            assemble(vm, buffer, 0);
            free(buffer);
        } else {
             fprintf(stderr, "shell.asm not found!\n");
             return 1;
        }
    } else {
        printf("Loading program from %s...\n", argv[1]);
        char *asm_code = load_file(argv[1]);
        
        if (!asm_code) {
            free(vm);
            return 1;
        }
        
        assemble(vm, asm_code, 0);
        free(asm_code);
    }
    
    execute(vm);

    return 0;
}
