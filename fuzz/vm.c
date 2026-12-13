/* libFuzzer harness for the interpreter.
 *
 * If the input assembles as it is (the seed programs do), that program runs.
 * Otherwise the bytes are read as choices for a generator that writes a
 * well-formed program: every instruction form the assembler accepts, labels
 * and jumps between them, DB data and interrupts, including INT 0xFF, which
 * assembles source the guest has written into memory. The generated source
 * must assemble. Programs run like the sandbox runs them, with no file
 * system, no display and a small instruction budget. */
#include "inventix.h"
#include "mmu.h"

#define MAX_INPUT 8192
#define BUDGET 4096
#define LABELS 16

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t pos;
} Choices;

typedef struct {
    char *text;
    size_t length;
    size_t capacity;
} Source;

static uint8_t next8(Choices *c) { return c->pos < c->size ? c->data[c->pos++] : 0; }
static uint16_t next16(Choices *c) {
    uint16_t lo = next8(c);
    return (uint16_t)(lo | next8(c) << 8);
}

static void emit(Source *s, const char *format, ...) {
    va_list args;
    for (;;) {
        size_t room = s->capacity - s->length;
        va_start(args, format);
        int n = vsnprintf(s->text + s->length, room, format, args);
        va_end(args);
        if (n < 0) abort();
        if ((size_t)n < room) {
            s->length += (size_t)n;
            return;
        }
        s->capacity = s->capacity * 2 + (size_t)n;
        s->text = realloc(s->text, s->capacity);
        if (!s->text) abort();
    }
}

/* A 16-bit operand in one of the spellings the assembler accepts. */
static void emit_value(Source *s, Choices *c) {
    uint16_t v = next16(c);
    switch (next8(c) % 7) {
    case 0: emit(s, "%u", v); break;
    case 1: emit(s, "0x%x", v); break;
    case 2: emit(s, "0X%04X", v); break;
    case 3: emit(s, "-%u", (unsigned)(v & 0x7fff)); break;
    case 4: emit(s, "%u", v & 0xff); break;
    case 5: emit(s, "L%u", v % LABELS); break;
    default: {
        char ch = (char)(0x20 + v % 95);
        if (ch == '\'' || ch == ';') ch = 'q';
        emit(s, "'%c'", ch);
    }
    }
}

static const char *const registers[] = {"AX", "BX", "CX", "DX", "SP"};

static void emit_instruction(Source *s, Choices *c) {
    static const char *const no_operand[] = {
        "NOP", "HLT", "NOT", "NOT AX", "RET", "STE", "CLE", "STG", "CLG",
        "STH", "CLH", "STL", "CLL", "MOV_BA", "STBA", "LDBA"};
    static const char *const alu[] = {
        "ADD", "SUB", "MUL", "DIV", "AND", "OR", "XOR", "CMP", "SHL", "SHR"};
    static const char *const branches[] = {"JMP", "JE", "JNE", "JG", "JL", "CALL"};
    static const unsigned interrupts[] = {0x10, 0x16, 0x21, 0xff};
    static const char *const stores[] = {"AX", "BX", "DX"};

    switch (next8(c) % 16) {
    case 0:
        emit(s, "%s", no_operand[next8(c) % 16]);
        break;
    case 1:
        emit(s, "%s %s", alu[next8(c) % 10], next8(c) & 1 ? "AX, " : "");
        emit_value(s, c);
        break;
    case 2:
        emit(s, "MOV %s, ", registers[next8(c) % 5]);
        emit_value(s, c);
        break;
    case 3:
        emit(s, "MOV [");
        emit_value(s, c);
        emit(s, "], %s", stores[next8(c) % 3]);
        break;
    case 4:
        emit(s, "MOV %s, [", next8(c) & 1 ? "AX" : "AL");
        emit_value(s, c);
        emit(s, "]");
        break;
    case 5:
        emit(s, "MOV AX, [%s+", next8(c) & 1 ? "BX" : "SP");
        emit_value(s, c);
        emit(s, "]");
        break;
    case 6:
        emit(s, "MOV [%s + ", next8(c) & 1 ? "BX" : "SP");
        emit_value(s, c);
        emit(s, "], AX");
        break;
    case 7:
        emit(s, "LDB AX, [BX+");
        emit_value(s, c);
        emit(s, "]");
        break;
    case 8:
        emit(s, "STB [BX+");
        emit_value(s, c);
        emit(s, "], AL");
        break;
    case 9:
        if (next8(c) & 1) {
            emit(s, "PUSH %s", registers[next8(c) % 4]);
        } else {
            emit(s, "PUSH ");
            emit_value(s, c);
        }
        break;
    case 10:
        emit(s, "POP %s", registers[next8(c) % 4]);
        break;
    case 11:
    case 12:
        emit(s, "%s ", branches[next8(c) % 6]);
        if (next8(c) % 4) emit(s, "L%u", next8(c) % LABELS);
        else emit_value(s, c);
        break;
    case 13: {
        /* Set AH for the service first, as a real program would. */
        uint8_t service = next8(c);
        unsigned ah = service & 1 ? 0x09 : service & 2 ? 0x0e : service & 4 ? 0x4c : service;
        emit(s, "MOV AX, 0x%02x%02x\nINT 0x%x", ah, next8(c), interrupts[next8(c) % 4]);
        break;
    }
    case 14: {
        unsigned n = next8(c) % 8;
        emit(s, "DB %u", next8(c));
        for (unsigned i = 0; i < n; i++) emit(s, ", %u", next8(c));
        break;
    }
    default: {
        /* A string, possibly assembly source for INT 0xFF to pick up. */
        static const char *const strings[] = {
            "MOV AX, 1", "HLT", "JMP 0", "DB 1, 2", "NOPE", "a: b: NOP", ""};
        emit(s, "DB \"%s\", 0", strings[next8(c) % 7]);
        break;
    }
    }
}

static char *generate(const uint8_t *data, size_t size) {
    Choices c = {data, size, 0};
    Source s = {malloc(256), 0, 256};
    if (!s.text) abort();
    s.text[0] = 0;
    bool defined[LABELS] = {false};

    while (c.pos < c.size) {
        uint8_t label = next8(&c);
        if (label < LABELS && !defined[label]) {
            emit(&s, "L%u: ", label);
            defined[label] = true;
        }
        emit_instruction(&s, &c);
        emit(&s, "\n");
    }
    for (unsigned i = 0; i < LABELS; i++)
        if (!defined[i]) emit(&s, "L%u: HLT\n", i);
    return s.text;
}

static void discard(VM *vm, const char *text, size_t length) {
    (void)vm; (void)text; (void)length;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

/* One VM for every input, reset to the state virtualmachine() returns. The
 * MMU stays off, so only the first 64 KiB of physical memory is reachable
 * and needs clearing. */
static VM *fresh_vm(void) {
    static VM *vm;
    if (!vm) {
        vm = virtualmachine();
        if (!vm || !vm->mmu.phys_mem) abort();
    }
    uint8_t *memory = vm->mmu.phys_mem;
    PTE page_table[MAX_PAGES];
    iv_copy(page_table, vm->mmu.page_table, sizeof(page_table));
    iv_zero(vm, sizeof(*vm));
    iv_copy(vm->mmu.page_table, page_table, sizeof(page_table));
    vm->mmu.phys_mem = memory;
    iv_zero(memory, sizeof(Memory));
    vm->c.r.sp = 0xfffe;
    vm->gpu.headless = true;
    vm->no_host_fs = true;
    vm->console = discard;
    return vm;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > MAX_INPUT) return -1;
    VM *vm = fresh_vm();

    char *source = malloc(size + 1);
    if (!source) abort();
    memcpy(source, data, size);
    source[size] = 0;
    int error_line;
    if (memchr(data, 0, size) || assemble_quiet(vm, source, 0, &error_line) < 0) {
        free(source);
        source = generate(data, size);
        iv_zero(vm->mmu.phys_mem, sizeof(Memory));
        if (assemble_quiet(vm, source, 0, &error_line) < 0) {
            fprintf(stderr, "generated program does not assemble (line %d):\n%s", error_line, source);
            abort();
        }
    }

    vm_begin(vm);
    while (!vm->halted && vm->retired < BUDGET) vm_step(vm);
    if (vm->retired > BUDGET) abort();

    free(source);
    return 0;
}
