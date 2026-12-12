#include "inventix.h"
#include "mmu.h"
#include <strings.h>

typedef struct {
    char name[32];
    uint16_t addr;
} Label;

typedef struct {
    Label labels[128];
    size_t count;
    uint32_t addr;
    uint8_t *bytes;
    bool emit;
} Assembly;

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) end--;
    *end = 0;
    return s;
}

static bool identifier(const char *s) {
    if (!isalpha((unsigned char)*s) && *s != '_') return false;
    while (*++s) if (!isalnum((unsigned char)*s) && *s != '_') return false;
    return true;
}

static int reg(const char *s) {
    const char *names[] = {"AX", "BX", "CX", "DX", "SP"};
    for (int i = 0; i < 5; i++)
        if (!strcasecmp(s, names[i])) return i;
    return -1;
}

static bool value(Assembly *a, char *s, uint16_t *v) {
    if (identifier(s)) {
        if (reg(s) >= 0) return false;
        if (!a->emit) return true;
        for (size_t i = 0; i < a->count; i++) {
            if (!strcmp(s, a->labels[i].name)) {
                *v = a->labels[i].addr;
                return true;
            }
        }
        return false;
    }
    if (strlen(s) == 3 && s[0] == '\'' && s[2] == '\'') {
        *v = (unsigned char)s[1];
        return true;
    }
    char *end;
    long n = strtol(s, &end, 0);
    if (end == s || *end || n < INT16_MIN || n > UINT16_MAX) return false;
    *v = (uint16_t)n;
    return true;
}

static bool byte_out(Assembly *a, uint8_t b) {
    if (a->addr >= sizeof(Memory)) return false;
    if (a->emit) a->bytes[a->addr] = b;
    a->addr++;
    return true;
}

static bool data(Assembly *a, char *s) {
    for (;;) {
        s = trim(s);
        if (*s == '"') {
            s++;
            while (*s && *s != '"')
                if (!byte_out(a, (uint8_t)*s++)) return false;
            if (*s++ != '"') return false;
        } else {
            char *end;
            long n = strtol(s, &end, 0);
            if (end == s || n < -128 || n > 255 || !byte_out(a, (uint8_t)n)) return false;
            s = end;
        }
        s = trim(s);
        if (!*s) return true;
        if (*s++ != ',') return false;
    }
}

/* First `c` in s outside character literals, so ',' and '+' are operands there. */
static char *unquoted(char *s, char c) {
    for (; *s; s++) {
        if (*s == '\'' && s[1] && s[2] == '\'') s += 2;
        else if (*s == c) return s;
    }
    return NULL;
}

/* Decode direct and base-plus-displacement operands. */
static bool memory(Assembly *a, char *s, int *base, uint16_t *v) {
    size_t n = strlen(s);
    if (n < 3 || s[0] != '[' || s[n-1] != ']') return false;
    s[n-1] = 0;
    s = trim(s+1);
    char *plus = unquoted(s, '+');
    if (plus) *plus++ = 0;
    s = trim(s);
    *base = reg(s);
    if (*base < 0) return !plus && value(a, s, v);
    if (*base != 1 && *base != 4) return false;
    return !plus || value(a, trim(plus), v);
}

static bool move(Assembly *a, char *dst, char *src, Opcode *op, uint16_t *v) {
    int base;
    if (*dst == '[') {
        if (!memory(a, dst, &base, v)) return false;
        int r = reg(src);
        if (base >= 0) {
            *op = base == 1 ? mov_bx_disp_ax : mov_sp_disp_ax;
            return r == 0;
        }
        if (r != 0 && r != 1 && r != 3) return false;
        *op = r == 0 ? mov_m_ax : r == 1 ? mov_m_bx : mov_m_dx;
        return true;
    }
    int r = reg(dst);
    if (*src == '[') {
        if (!memory(a, src, &base, v)) return false;
        if (base < 0 && !strcasecmp(dst, "AL")) { *op = mov_al_m; return true; }
        *op = base < 0 ? mov_ax_m : base == 1 ? mov_ax_bx_disp : mov_ax_sp_disp;
        return r == 0;
    }
    if (r < 0) return false;
    *op = (Opcode)(mov + r);
    return value(a, src, v);
}

/* LDB AX, [BX+disp] and STB [BX+disp], AL; the displacement defaults to 0. */
static bool byte_move(Assembly *a, Opcode op, char *dst, char *src, uint16_t *v) {
    char *reg_operand = op == ldb_bx_disp ? dst : src;
    char *mem_operand = op == ldb_bx_disp ? src : dst;
    int base;
    if (strcasecmp(reg_operand, op == ldb_bx_disp ? "AX" : "AL")) return false;
    return *mem_operand == '[' && memory(a, mem_operand, &base, v) && base == 1;
}

static bool instruction(Assembly *a, char *mn, char *args) {
    Opcode op = 0;
    for (int i = 1; i <= UINT8_MAX; i++) {
        if (map((Opcode)i) && !strcasecmp(mn, get_mnemonic((Opcode)i))) {
            op = (Opcode)i;
            break;
        }
    }
    if (!op) return false;
    if (map(op) == 1) {
        if (*args && !(op == not_op && reg(args) == 0)) return false;
        return byte_out(a, op);
    }

    char *second = unquoted(args, ',');
    if (second) {
        *second++ = 0;
        second = trim(second);
    } else {
        /* Also accept the original whitespace-separated register syntax. */
        char *space = strpbrk(args, " \t");
        if (space && (op == mov || !strncasecmp(args, "AX", 2))) {
            *space++ = 0;
            second = trim(space);
        }
    }
    args = trim(args);
    uint16_t v = 0;
    if (op == mov) {
        if (!second || !move(a, args, second, &op, &v)) return false;
    } else if (op == ldb_bx_disp || op == stb_bx_disp) {
        if (!second || !byte_move(a, op, args, second, &v)) return false;
    } else if (op == push || op == pop) {
        int r = reg(args);
        if (second || r == 4) return false;
        if (r >= 0) v = (uint16_t)r;
        else if (op == pop || !value(a, args, &v)) return false;
    } else {
        if (second) {
            bool accumulator = op == add || op == sub || op == mul || op == div_op ||
                op == and_op || op == or_op || op == xor_op || op == cmp || op == shl || op == shr;
            if (!accumulator || reg(args) != 0) return false;
            args = second;
        }
        if (!value(a, args, &v)) return false;
    }
    return byte_out(a, op) && byte_out(a, (uint8_t)v) && byte_out(a, (uint8_t)(v >> 8));
}

static bool line(Assembly *a, char *s) {
    /* Delimiters inside DB strings and character literals are data. */
    char quote = 0, *colon = NULL;
    for (char *p = s; *p; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '"' || *p == '\'') quote = *p;
        else if (*p == ';') { *p = 0; break; }
        else if (*p == ':') colon = p;
    }
    if (quote) return false;
    if (colon) {
        *colon = 0;
        s = trim(s);
        if (!identifier(s) || reg(s) >= 0 || strlen(s) >= sizeof(a->labels[0].name) ||
            a->addr >= sizeof(Memory)) return false;
        if (!a->emit) {
            if (a->count == sizeof(a->labels) / sizeof(Label)) return false;
            for (size_t i = 0; i < a->count; i++)
                if (!strcmp(s, a->labels[i].name)) return false;
            Label *label = &a->labels[a->count++];
            strcpy(label->name, s);
            label->addr = (uint16_t)a->addr;
        }
        s = colon + 1;
    }
    s = trim(s);
    if (!*s) return true;
    char *args = s + strcspn(s, " \t");
    if (*args) *args++ = 0;
    args = trim(args);
    return !strcasecmp(s, "DB") ? data(a, args) : instruction(a, s, args);
}

int assemble_quiet(VM *vm, const char *source, uint16_t start_addr, int *error_line) {
    Assembly a = {0};
    int size = -1;
    if (error_line) *error_line = 0;
    a.bytes = malloc(sizeof(Memory));
    if (!a.bytes) return -1;
    for (int pass = 0; pass < 2; pass++) {
        char *copy = strdup(source);
        if (!copy) goto done;
        a.addr = start_addr;
        a.emit = pass == 1;
        char *s = copy;
        for (int n = 1; s; n++) {
            char *next = strchr(s, '\n');
            if (next) *next++ = 0;
            if (!line(&a, s)) {
                if (error_line) *error_line = n;
                free(copy);
                goto done;
            }
            s = next;
        }
        free(copy);
    }
    for (uint32_t i = start_addr; i < a.addr; i++)
        mmu_write8(vm, (uint16_t)i, a.bytes[i]);
    size = (int)(a.addr - start_addr);
done:
    free(a.bytes);
    return size;
}

int assemble(VM *vm, const char *source, uint16_t start_addr) {
    int error_line = 0;
    int size = assemble_quiet(vm, source, start_addr, &error_line);
    if (error_line) fprintf(stderr, "Assembly error on line %d\n", error_line);
    return size;
}
