/* Sandbox runner for untrusted programs.
 *
 * Reads at most 16 KiB of assembly from stdin, assembles it at address 0,
 * optionally preloads the built-in classifier field at 0x6000 (--field),
 * and interprets it under a hard instruction budget. stdout then receives
 * exactly one 4096-byte frame (video memory at 0xA000 when the run ends,
 * zeros if it never started) followed by one JSON status line. Guest
 * console output is captured into that line rather than written out.
 *
 * Built for WASI it needs no files, environment or clock; see the README
 * for running it under wasmtime. The exit status is 0 when the status is
 * "ok" and 1 otherwise. */
#include "inventix.h"
#include "mmu.h"
#include "sandbox_field.h"
#include <inttypes.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define MAX_SOURCE 16384
#define DEFAULT_BUDGET 10000000u
#define MAX_BUDGET 100000000u
#define MAX_OUTPUT 1024
#define FIELD_ADDRESS 0x6000

static char source[MAX_SOURCE + 1];
static uint8_t frame[FRAME_SIZE];

static char output[MAX_OUTPUT];
static size_t output_length;
static bool output_truncated;

static void capture(VM *vm, const char *text, size_t length) {
    (void)vm;
    size_t room = MAX_OUTPUT - output_length;
    if (length > room) {
        length = room;
        output_truncated = true;
    }
    memcpy(output + output_length, text, length);
    output_length += length;
}

/* Writes bytes as a JSON string. Bytes outside printable ASCII become
 * \u00XX escapes, so the line stays ASCII whatever the guest prints. */
static void put_json_string(const char *text, size_t length) {
    putchar('"');
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '"' || c == '\\') printf("\\%c", c);
        else if (c == '\n') fputs("\\n", stdout);
        else if (c < 0x20 || c >= 0x7f) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

static bool parse_budget(const char *s, uint64_t *budget) {
    if (!isdigit((unsigned char)*s)) return false;
    char *end;
    errno = 0;
    unsigned long long n = strtoull(s, &end, 10);
    if (*end || errno || n == 0 || n > MAX_BUDGET) return false;
    *budget = n;
    return true;
}

static const char *status_for(const char *exit_reason) {
    if (!strcmp(exit_reason, "hlt") || !strcmp(exit_reason, "guest_exit")) return "ok";
    if (!strcmp(exit_reason, "max_instr")) return "budget_exceeded";
    if (!strcmp(exit_reason, "interrupted")) return "no_input";
    return "fault";
}

int main(int argc, char *argv[]) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const char *status = NULL;
    const char *exit_reason = "";
    int exit_code = 0;
    int error_line = 0;
    uint64_t budget = DEFAULT_BUDGET;
    bool field = false;
    VM *vm = NULL;

    for (int i = 1; i < argc && !status; i++) {
        if (!strcmp(argv[i], "--field")) field = true;
        else if (!strcmp(argv[i], "--max-instr") && i + 1 < argc && parse_budget(argv[i + 1], &budget)) i++;
        else status = "usage_error";
    }

    size_t length = 0;
    if (!status) {
        length = fread(source, 1, sizeof(source), stdin);
        if (ferror(stdin)) status = "input_error";
        else if (length > MAX_SOURCE) status = "input_too_large";
        source[length < MAX_SOURCE ? length : MAX_SOURCE] = 0;
    }
    if (!status) {
        /* The assembler reads a C string, so a NUL byte would hide the rest. */
        const char *nul = memchr(source, 0, length);
        if (nul) {
            error_line = 1;
            for (const char *p = source; p < nul; p++) error_line += *p == '\n';
            status = "assembly_error";
        }
    }
    if (!status) {
        vm = virtualmachine();
        if (!vm || !vm->mmu.phys_mem) status = "out_of_memory";
    }
    if (!status) {
        vm->gpu.headless = true;
        vm->no_host_fs = true;
        vm->console = capture;
        if (assemble_quiet(vm, source, 0, &error_line) < 0) status = "assembly_error";
    }
    if (!status) {
        if (field) iv_copy(vm->mmu.phys_mem + FIELD_ADDRESS, sandbox_field, sizeof(sandbox_field));
        vm_begin(vm);
        while (!vm->halted && vm->retired < budget) vm_step(vm);
        if (!vm->halted) vm_stop(vm, "max_instr", 0);
        exit_reason = vm->exit_reason;
        exit_code = vm->exit_code;
        status = status_for(exit_reason);
        for (int i = 0; i < FRAME_SIZE; i++) frame[i] = mmu_read8(vm, (uint16_t)(VIDEO_BASE + i));
    }

    fwrite(frame, 1, sizeof(frame), stdout);
    printf("{\"status\":\"%s\",\"exit_reason\":\"%s\",\"exit_code\":%d,\"retired\":%" PRIu64
           ",\"presents\":%" PRIu64 ",\"denied_file_calls\":%" PRIu32 ",\"error_line\":%d,\"output\":",
           status, exit_reason, exit_code, vm ? vm->retired : 0, vm ? vm->gpu.presents : 0,
           vm ? vm->denied_file_calls : 0, error_line);
    put_json_string(output, output_length);
    printf(",\"output_truncated\":%s}\n", output_truncated ? "true" : "false");
    bool written = fflush(stdout) == 0 && !ferror(stdout);

    if (vm) {
        mmu_free(vm);
        free(vm);
    }
    return written && !strcmp(status, "ok") ? 0 : 1;
}
