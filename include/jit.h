#ifndef INVENTIX_JIT_H
#define INVENTIX_JIT_H

#include "inventix.h"

/* JIT Compiler Settings */
#define JIT_CACHE_SIZE 0x10000 /* One slot per guest address */
#define JIT_BLOCK_SIZE 4096    /* Max size of one compiled block in bytes */

typedef void (*jit_func)(VM *vm);

/* JIT Context */
typedef struct {
    void *executable_memory;     /* Base pointer to RWX memory */
    size_t memory_size;          /* Total size */
    size_t current_offset;       /* Current allocation offset */
    jit_func cache[JIT_CACHE_SIZE]; /* Lookup table: Address -> Function Ptr */
} JITContext;

/* API */
void jit_init(VM *vm);
void jit_free(VM *vm);
jit_func jit_compile(VM *vm, uint16_t start_addr);
void jit_clear_cache(VM *vm);

#endif
