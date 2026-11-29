#include "../include/inventix.h"
#include "../include/jit.h"
#include "../include/mmu.h"

int main(int argc, char *argv[]) {
    VM *vm = virtualmachine();
    const char *frame_path = NULL;
    char *file_to_load = NULL;
    if (!vm) return 1; /* Check allocation */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--debug") == 0) {
            vm->debug_mode = true;
            printf("[DEBUG MODE ENABLED]\n");
        } else if (strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--jit") == 0) {
            jit_init(vm);
        } else if (strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--mmu") == 0) {
            mmu_enable(vm, true);
        } else if (strcmp(argv[i], "--headless") == 0) {
            vm->gpu.headless = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frame_path = argv[++i];
        } else if (argv[i][0] == '-' || file_to_load) {
            fprintf(stderr, "Unexpected argument: %s\n", argv[i]);
            return 1;
        } else {
            file_to_load = argv[i];
        }
    }
    
    if (frame_path) {
        if (!vm->gpu.headless) {
            fprintf(stderr, "--frames requires --headless\n");
            return 1;
        }
        vm->gpu.frames = fopen(frame_path, "ab");
        if (!vm->gpu.frames) { perror(frame_path); return 1; }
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
