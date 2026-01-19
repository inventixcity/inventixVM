#include "../include/inventix.h"

int main(int argc, char *argv[]) {
    VM *vm = virtualmachine();
    char *file_to_load = NULL;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--debug") == 0) {
            vm->debug_mode = true;
            printf("[DEBUG MODE ENABLED]\n");
        } else {
            file_to_load = argv[i];
        }
    }
    
    if (!file_to_load) {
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
        printf("Loading program from %s...\n", file_to_load);
        char *asm_code = load_file(file_to_load);
        
        if (!asm_code) {
            free(vm);
            return 1;
        }
        
        assemble(vm, asm_code, 0);
        free(asm_code);
    }
    
    if (vm->debug_mode) {
        printf("Starting in Debug Mode. Type 'help' for commands.\n");
        /* Initial break to let user set breakpoints or inspect */
        debug_interface(vm); 
    }
    
    execute(vm);

    return 0;
}
