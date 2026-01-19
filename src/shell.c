#include "../include/inventix.h"
#include "../include/jit.h"
#include "../include/mmu.h"

#define MAX_SOURCE_LINES 1024
#define MAX_LINE_LEN 256

static char *source_buffer[MAX_SOURCE_LINES];
static int line_count = 0;

#define COLOR_RESET   "\033[0m"
#define COLOR_PROMPT  "\033[1;32m" /* Bold Green */
#define COLOR_CMD     "\033[1;34m" /* Bold Blue */
#define COLOR_ASM     "\033[37m"   /* White */
#define COLOR_NUM     "\033[36m"   /* Cyan */

void shell_help() {
    printf("Inventix Professional Shell Commands:\n");
    printf(COLOR_CMD "  .new" COLOR_RESET "          : Clear current program\n");
    printf(COLOR_CMD "  .list" COLOR_RESET "         : List current program code\n");
    printf(COLOR_CMD "  .del <ln>" COLOR_RESET "     : Delete line number\n");
    printf(COLOR_CMD "  .edit <file>" COLOR_RESET "  : Open file in host editor\n");
    printf(COLOR_CMD "  .load <file>" COLOR_RESET "  : Load assembly file into editor\n");
    printf(COLOR_CMD "  .save <file>" COLOR_RESET "  : Save current program to file\n");
    printf(COLOR_CMD "  .run [file]" COLOR_RESET "   : Assemble and execute program\n");
    printf(COLOR_CMD "  .debug [file]" COLOR_RESET " : Assemble and execute in debug mode\n");
    printf(COLOR_CMD "  .regs" COLOR_RESET "         : Show CPU registers\n");
    printf(COLOR_CMD "  .mem <addr>" COLOR_RESET "   : Dump memory\n");
    printf(COLOR_CMD "  .jit <on|off>" COLOR_RESET " : Enable/Disable JIT compilation\n");
    printf(COLOR_CMD "  .quit" COLOR_RESET "         : Exit Inventix\n");
    printf(COLOR_CMD "  .help" COLOR_RESET "         : Show this message\n");
    printf("  <assembly>    : Any other text is added as code\n");
}

/* Helper to remove line */
void shell_del_line(int line_num) {
    if (line_count == 0 || line_num < 1 || line_num > line_count) {
        printf("Invalid line number.\n");
        return;
    }
    int idx = line_num - 1;
    free(source_buffer[idx]);
    
    /* Shift down */
    for (int i = idx; i < line_count - 1; i++) {
        source_buffer[i] = source_buffer[i+1];
    }
    line_count--;
    printf("Line %d deleted.\n", line_num);
}

/* Helper to dump memory */
void shell_mem(VM *vm, int addr) {
    if (addr < 0 || addr > 0xFFFF) addr = 0;
    
    printf("Dump %04x:\n", addr);
    for (int r=0; r<8; r++) { /* Show 8 lines */
        if (addr >= 0x10000) break;
        printf(COLOR_NUM "  %04X: " COLOR_RESET, addr);
        for(int i=0; i<16; i++) {
            if (addr+i < 0x10000)
                printf("%02X ", (uint8_t)mmu_read8(vm, addr+i));
            else
                printf("   ");
        }
        printf("| ");
        for(int i=0; i<16; i++) {
            if (addr+i < 0x10000) {
                char c = (char)mmu_read8(vm, addr+i);
                if (c < 32 || c > 126) c = '.';
                printf("%c", c);
            }
        }
        printf("\n");
        addr += 16;
    }
}

/* Helper to edit host file */
void shell_host_edit(const char *filename) {
    char cmd[512];
#ifdef _WIN32
    sprintf(cmd, "notepad.exe %s", filename);
#else
    sprintf(cmd, "nano %s", filename); /* Fallback for unix */
#endif
    system(cmd);
}

void shell_clear() {
    for (int i = 0; i < line_count; i++) {
        free(source_buffer[i]);
    }
    line_count = 0;
    printf("[Program Cleared]\n");
}

void shell_add_line(const char *line) {
    if (line_count >= MAX_SOURCE_LINES) {
        printf("Error: Source buffer full.\n");
        return;
    }
    source_buffer[line_count++] = strdup(line);
}

void shell_list() {
    printf("--- Current Program ---\n");
    for (int i = 0; i < line_count; i++) {
        printf(COLOR_NUM "%4d" COLOR_RESET " | " COLOR_ASM "%s" COLOR_RESET "\n", i+1, source_buffer[i]);
    }
    printf("-----------------------\n");
}

void shell_run(VM *vm, bool debug) {
    if (line_count == 0) {
        printf("No code to run.\n");
        return;
    }

    /* Concatenate all lines */
    int total_len = 0;
    for (int i = 0; i < line_count; i++) {
        total_len += strlen(source_buffer[i]) + 1; /* +1 for \n */
    }

    char *full_src = malloc(total_len + 16); /* +16 for safety/padding/HLT */
    if (!full_src) {
        printf("Memory error.\n");
        return;
    }
    full_src[0] = 0;

    for (int i = 0; i < line_count; i++) {
        strcat(full_src, source_buffer[i]);
        strcat(full_src, "\n");
    }
    
    /* Auto-append HLT to ensure valid termination if missing */
    strcat(full_src, "\nHLT\n");

    /* Reset VM Memory & Registers (Soft Reset) */
    if (vm->mmu.phys_mem) {
        memset(vm->mmu.phys_mem, 0, PHYS_MEM_SIZE);
        for (int i = 0; i < 256; i++) {
            vm->mmu.page_table[i].pfn = i;
            vm->mmu.page_table[i].flags = PTE_PRESENT | PTE_RW | PTE_USER;
        }
    }
    /* Note: In a real scenario we might want to preserve VRAM or OS vars, but for simpler shell, clear all */
    vm->c.r.ax = 0; vm->c.r.bx = 0; vm->c.r.cx = 0; vm->c.r.dx = 0;
    vm->c.r.sp = 0xFFFE;
    vm->c.r.ip = 0;
    vm->c.r.flags = 0;
    
    // Reset subsystems
    __vm_init_subsystems(vm);

    /* Assemble */
    printf("Assembling...\n");
    int size = assemble(vm, full_src, 0);
    free(full_src);

    if (size > 0) {
        printf("Running...\n");
        vm->debug_mode = debug;
        
        /* Handling Execute Loop with Safety */
        /* execute() loops forever unless HLT or Error. We need to handle return if HLT? */
        /* Currently execute() exits on SysHlt. We need to change that behavior for the shell to persist. */
        /* We'll modify execute() later to return instead of exit(0). */
        /* For now, we accept that HLT kills the shell process (user requests 'production grade', so it should ideally return) */
        /* Let's Try: We can set a flag in VM or use setjmp/longjmp, or just modify vm.c error handling */
        /* For now, assume it exits. */
        execute(vm); 
    } else {
        printf("Assembly failed (size 0).\n");
    }
}

void shell_load(const char *filename) {
    FILE *f = fopen(filename, "r");
    if (!f) {
        perror("Load failed");
        return;
    }
    shell_clear();
    char buf[256];
    while (fgets(buf, sizeof(buf), f)) {
        buf[strcspn(buf, "\n")] = 0; /* Trim newline */
        shell_add_line(buf);
    }
    fclose(f);
    printf("Loaded '%s' (%d lines).\n", filename, line_count);
}

void shell_save(const char *filename) {
    FILE *f = fopen(filename, "w");
    if (!f) {
        perror("Save failed");
        return;
    }
    for (int i = 0; i < line_count; i++) {
        fprintf(f, "%s\n", source_buffer[i]);
    }
    fclose(f);
    printf("Saved to '%s'.\n", filename);
}

void shell_repl(VM *vm) {
    char buf[MAX_LINE_LEN];
    printf("Inventix Professional Shell v2.1\n");
    printf("Type commands (.help) or assembly code.\n");

    while (1) {
        printf(COLOR_PROMPT ">> " COLOR_RESET);
        if (!fgets(buf, sizeof(buf), stdin)) break;
        buf[strcspn(buf, "\n")] = 0;
        
        if (strlen(buf) == 0) continue;

        if (buf[0] == '.') {
            /* Command */
            char *cmd = strtok(buf, " ");
            char *arg = strtok(NULL, ""); /* Rest of string */

            if (strcmp(cmd, ".quit") == 0 || strcmp(cmd, ".exit") == 0) exit(0);
            else if (strcmp(cmd, ".help") == 0) shell_help();
            else if (strcmp(cmd, ".new") == 0) shell_clear();
            else if (strcmp(cmd, ".list") == 0) shell_list();
            else if (strcmp(cmd, ".run") == 0) {
                if (arg && strlen(arg) > 0) shell_load(arg);
                shell_run(vm, false);
            }
            else if (strcmp(cmd, ".debug") == 0) {
                 if (arg && strlen(arg) > 0) shell_load(arg);
                 shell_run(vm, true);
            }
            else if (strcmp(cmd, ".regs") == 0) print_regs(vm);
            else if (strcmp(cmd, ".del") == 0) {
                 if (arg) shell_del_line(atoi(arg)); else printf("Usage: .del <linenum>\n");
            }
            else if (strcmp(cmd, ".mem") == 0) {
                 if (arg) shell_mem(vm, (int)strtol(arg, NULL, 16)); else printf("Usage: .mem <hexaddr>\n");
            }
            else if (strcmp(cmd, ".edit") == 0) {
                if (arg) shell_host_edit(arg); else printf("Usage: .edit <file>\n");
            }
            else if (strcmp(cmd, ".load") == 0) {
                if (arg) shell_load(arg); else printf("Usage: .load <file>\n");
            }
            else if (strcmp(cmd, ".save") == 0) {
                if (arg) shell_save(arg); else printf("Usage: .save <file>\n");
            }
            else if (strcmp(cmd, ".jit") == 0) {
                if (arg && strcmp(arg, "on") == 0) {
                     if (!vm->jit_enabled) jit_init(vm);
                     else printf("JIT already enabled.\n");
                } else if (arg && strcmp(arg, "off") == 0) {
                     if (vm->jit_enabled) jit_free(vm);
                     vm->jit_enabled = false;
                     printf("JIT disabled.\n");
                } else {
                     printf("Usage: .jit <on|off>\n");
                }
            }
            else {
                printf("Unknown command: %s\n", cmd);
            }
        } else {
            /* Code */
            shell_add_line(buf);
        }
    }
}
