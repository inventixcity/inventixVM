#include "inventix.h"
#include "jit.h"
#include "mmu.h"
#include "platform.h"
#include <inttypes.h>

static bool number(const char *s, uint64_t limit, uint64_t *value) {
    if (!isdigit((unsigned char)*s)) return false;
    char *end;
    errno = 0;
    uintmax_t n = strtoumax(s, &end, s[0] == '0' && tolower((unsigned char)s[1]) == 'x' ? 16 : 10);
    if (*end || errno || n > limit) return false;
    *value = (uint64_t)n;
    return true;
}

static bool preload(VM *vm, uint16_t address, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return false; }
    size_t capacity = sizeof(Memory) - address;
    /* Initial page mappings are identity. Check for an extra byte at the boundary. */
    size_t bytes = fread(vm->mmu.phys_mem + address, 1, capacity, f);
    bool ok = (bytes < capacity || fgetc(f) == EOF) && !ferror(f);
    if (!ok) fprintf(stderr, "Cannot fit or read %s at 0x%04x\n", path, address);
    fclose(f);
    return ok;
}

static bool write_stats(VM *vm, const char *path, uint64_t elapsed_us) {
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return false; }
    int n = fprintf(f, "{\"retired_instructions\":%" PRIu64 ",\"presents\":%" PRIu64
                    ",\"exit_reason\":\"%s\",\"wall_ms\":%.3f}\n",
                    vm->retired, vm->gpu.presents, vm->exit_reason, elapsed_us / 1000.0);
    if (fclose(f) != 0 || n < 0) { perror(path); return false; }
    return true;
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* Opcodes that share a mnemonic, such as the MOV forms, share one count. */
static bool write_profile(VM *vm, const char *path) {
    const char *names[256];
    size_t n = 0;
    for (int op = 0; op < 256; op++) {
        if (!map((Opcode)op)) continue;
        const char *name = get_mnemonic((Opcode)op);
        bool seen = false;
        for (size_t k = 0; k < n && !seen; k++) seen = !strcmp(names[k], name);
        if (!seen) names[n++] = name;
    }
    qsort(names, n, sizeof(*names), by_name);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return false; }
    bool ok = fputc('{', f) != EOF;
    for (size_t k = 0; k < n; k++) {
        uint64_t count = 0;
        for (int op = 0; op < 256; op++)
            if (map((Opcode)op) && !strcmp(get_mnemonic((Opcode)op), names[k]))
                count += vm->profile[op];
        if (fprintf(f, "%s\"%s\":%" PRIu64, k ? "," : "", names[k], count) < 0) ok = false;
    }
    if (fputs("}\n", f) == EOF) ok = false;
    if (fclose(f) != 0 || !ok) { perror(path); return false; }
    return true;
}

int main(int argc, char *argv[]) {
    const char *program = NULL, *frames = NULL, *stats = NULL, *profile = NULL, *load = NULL;
    static uint64_t counts[256];
    uint64_t address = 0;
    bool jit = false;
    int status = 1;
    VM *vm = virtualmachine();
    if (!vm) return 1;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "-d") || !strcmp(arg, "--debug")) vm->debug_mode = true;
        else if (!strcmp(arg, "-j") || !strcmp(arg, "--jit")) jit = true;
        else if (!strcmp(arg, "-m") || !strcmp(arg, "--mmu")) mmu_enable(vm, true);
        else if (!strcmp(arg, "--no-host-fs")) vm->no_host_fs = true;
        else if (!strcmp(arg, "--headless")) vm->gpu.headless = true;
        else if (!strcmp(arg, "--frames") && i + 1 < argc) frames = argv[++i];
        else if (!strcmp(arg, "--stats") && i + 1 < argc) stats = argv[++i];
        else if (!strcmp(arg, "--profile") && i + 1 < argc) profile = argv[++i];
        else if (!strcmp(arg, "--max-instr") && i + 1 < argc &&
                 number(argv[i+1], UINT64_MAX, &vm->max_instr)) {
            i++;
            vm->budget_set = true;
        } else if (!strcmp(arg, "--load") && !load && i + 2 < argc &&
                   number(argv[i+1], UINT16_MAX, &address)) {
            i += 2;
            load = argv[i];
        } else if (arg[0] != '-' && !program) program = arg;
        else {
            fprintf(stderr, "Invalid argument: %s\n", arg);
            goto done;
        }
    }
    if (frames && !vm->gpu.headless) {
        fprintf(stderr, "--frames requires --headless\n");
        goto done;
    }
    if (!program && (stats || profile || load || vm->budget_set || frames)) {
        fprintf(stderr, "Run-control and capture options require a program\n");
        goto done;
    }
    if (jit) {
        if (stats || profile || vm->budget_set)
            fprintf(stderr, "Instruction accounting uses the interpreter.\n");
        else jit_init(vm);
    }
    if (!program) {
        vm->shell_mode = true;
        shell_repl(vm);
        status = 0;
        goto done;
    }

    char *source = load_file(program);
    if (!source) goto done;
    int length = assemble(vm, source, 0);
    free(source);
    if (length <= 0 || (load && !preload(vm, (uint16_t)address, load))) goto done;
    if (frames) {
        vm->gpu.frames = fopen(frames, "ab");
        if (!vm->gpu.frames) { perror(frames); goto done; }
    }

    if (profile) vm->profile = counts;
    uint64_t start = platform_us();
    execute(vm);
    uint64_t elapsed = platform_us() - start;
    status = vm->exit_code;
    if (stats && !write_stats(vm, stats, elapsed)) status = 1;
    if (profile && !write_profile(vm, profile)) status = 1;
    if (vm->budget_set && !strcmp(vm->exit_reason, "max_instr"))
        fprintf(stderr, "Instruction budget exhausted.\n");

done:
    if (vm->gpu.frames && fclose(vm->gpu.frames) != 0) status = 1;
    gpu_close(vm);
    for (int i = 0; i < MAX_OPEN_FILES; i++) vfs_close(vm, i);
    jit_free(vm);
    mmu_free(vm);
    free(vm);
    return status;
}
