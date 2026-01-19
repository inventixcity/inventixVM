#include "../include/inventix.h"
#include "../include/jit.h"
#include "../include/mmu.h"

int main(int argc, char *argv[]) {
    VM *vm = virtualmachine();
    char *file_to_load = NULL;
    if (!vm) return 1; /* Check allocation */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--debug") == 0) {
            vm->debug_mode = true;
            printf("[DEBUG MODE ENABLED]\n");
        } else if (strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--jit") == 0) {
            jit_init(vm);
            printf("[JIT COMPILATION ENABLED]\n");
        } else if (strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--mmu") == 0) {
            mmu_enable(vm, true);
        } else {
            file_to_load = argv[i];
        }
    }
    
    if (!file_to_load) {
        /* No file? Launch Professional Shell */
        vm->shell_mode = true;
        shell_repl(vm);
        /* shell_repl loops until exit */
         free(vm);
         return 0;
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
        debugger_attach(vm); 
    }
    
    execute(vm);

    if (vm->jit_enabled) jit_free(vm);
    if (vm) free(vm);

    return 0;
}
