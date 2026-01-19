#ifndef MMU_H
#define MMU_H

#include "inventix.h"

/* Access Types */
typedef enum {
    ACCESS_READ,
    ACCESS_WRITE,
    ACCESS_EXEC
} AccessType;

/* PTE Flags definitions (keep macros here) */
#define PTE_PRESENT 0x01
#define PTE_RW      0x02
#define PTE_USER    0x04
#define PTE_ACCESSED 0x20
#define PTE_DIRTY   0x40

/* Function Prototypes */
void mmu_init(VM *vm);
void mmu_free(VM *vm);
void mmu_enable(VM *vm, bool enable);

/* Translation & Access */
/* Returns true if success, false if fault (and raises interrupt) */
bool mmu_translate(VM *vm, uint16_t vaddr, AccessType type, uint32_t *paddr_out);

/* Reads/Writes with MMU Checks */
uint8_t mmu_read8(VM *vm, uint16_t addr);
uint16_t mmu_read16(VM *vm, uint16_t addr);
void mmu_write8(VM *vm, uint16_t addr, uint8_t val);
void mmu_write16(VM *vm, uint16_t addr, uint16_t val);

/* Helper to map pages (For OS/Loader usage) */
void mmu_map_page(VM *vm, uint8_t vpn, uint32_t pfn, uint16_t flags);

#endif
