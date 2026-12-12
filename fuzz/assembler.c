/* libFuzzer harness for the assembler.
 *
 * The input is assembly source. It is assembled at three start addresses,
 * the last one close to the top of memory so programs run off the end. The
 * assembler must either succeed and stay inside memory or name the line it
 * rejected. */
#include "inventix.h"
#include "mmu.h"

#define MAX_SOURCE 16384

static VM *vm;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const uint16_t starts[] = {0x0000, 0x8000, 0xfff0};
    if (size > MAX_SOURCE) return -1;
    if (!vm) {
        vm = virtualmachine();
        if (!vm) abort();
        vm->gpu.headless = true;
        vm->no_host_fs = true;
    }

    char *source = malloc(size + 1);
    if (!source) abort();
    memcpy(source, data, size);
    source[size] = 0;

    int lines = 1;
    for (const char *p = source; *p; p++) lines += *p == '\n';

    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); i++) {
        int error_line = -1;
        int n = assemble_quiet(vm, source, starts[i], &error_line);
        if (n >= 0) {
            if (error_line != 0 || (long)n > 0x10000L - starts[i]) abort();
        } else if (error_line < 1 || error_line > lines) {
            abort();
        }
    }
    free(source);
    return 0;
}
