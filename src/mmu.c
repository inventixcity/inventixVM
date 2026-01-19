#include "../include/mmu.h"
#include "../include/inventix.h"

void mmu_init(VM *vm) {
    if (!vm) return;
    
    vm->mmu.enabled = false;
    vm->mmu.phys_mem = (uint8_t*)malloc(PHYS_MEM_SIZE);
    if (!vm->mmu.phys_mem) {
        fprintf(stderr, "MMU: Failed to allocate physical memory\n");
        exit(1);
    }
    memset(vm->mmu.phys_mem, 0, PHYS_MEM_SIZE);
    memset(vm->mmu.page_table, 0, sizeof(vm->mmu.page_table));
    
    /* Identity Map first 64KB for compatibility */
    for (int i = 0; i < MAX_PAGES; i++) {
        vm->mmu.page_table[i].pfn = i;
        vm->mmu.page_table[i].flags = PTE_PRESENT | PTE_RW | PTE_USER;
    }
    
    printf("MMU Initialized. Physical Memory: %d bytes\n", PHYS_MEM_SIZE);
}

void mmu_free(VM *vm) {
    if (vm->mmu.phys_mem) {
        free(vm->mmu.phys_mem);
        vm->mmu.phys_mem = NULL;
    }
}

void mmu_enable(VM *vm, bool enable) {
    vm->mmu.enabled = enable;
    if (enable) printf("MMU Enabled.\n");
    else printf("MMU Disabled.\n");
}

void mmu_map_page(VM *vm, uint8_t vpn, uint32_t pfn, uint16_t flags) {
    if (vpn >= MAX_PAGES) return;
    vm->mmu.page_table[vpn].pfn = pfn;
    vm->mmu.page_table[vpn].flags = flags;
}

bool mmu_translate(VM *vm, uint16_t vaddr, AccessType type, uint32_t *paddr_out) {
    if (!vm->mmu.enabled) {
        /* Bypass MMU - Direct Mapping to bottom of Phys Mem */
        *paddr_out = (uint32_t)vaddr;
        return true;
    }

    uint8_t vpn = (vaddr >> VPN_SHIFT) & VPN_MASK;
    uint8_t offset = vaddr & PAGE_MASK;
    
    PTE *entry = &vm->mmu.page_table[vpn];

    /* 1. Check Present */
    if (!(entry->flags & PTE_PRESENT)) {
        vm->mmu.page_fault_addr = vaddr;
        /* Trigger Page Fault Interrupt (0x0E) */
        printf("Page Fault (Not Present): VA %04X, VPN %02X\n", vaddr, vpn);
        __int(vm, 0x0E); 
        return false;
    }

    /* 2. Check Permissions */
    if (type == ACCESS_WRITE && !(entry->flags & PTE_RW)) {
        vm->mmu.page_fault_addr = vaddr;
        printf("Page Fault (Write Protect): VA %04X, VPN %02X\n", vaddr, vpn);
        __int(vm, 0x0E);
        return false;
    }

    /* 3. Update Accessed/Dirty Bits */
    entry->flags |= PTE_ACCESSED;
    if (type == ACCESS_WRITE) entry->flags |= PTE_DIRTY;

    /* 4. Calculate Physical Address */
    uint32_t phys_addr = (entry->pfn * PAGE_SIZE) + offset;
    
    if (phys_addr >= PHYS_MEM_SIZE) {
        /* Physical Memory OOB? Should not happen if PFN is valid */
        fprintf(stderr, "MMU Critical: Resolved Phys Addr %05X OOB\n", phys_addr);
        error(vm, ErrMem);
        return false;
    }

    *paddr_out = phys_addr;
    return true;
}

uint8_t mmu_read8(VM *vm, uint16_t addr) {
    uint32_t paddr;
    if (mmu_translate(vm, addr, ACCESS_READ, &paddr)) {
        return vm->mmu.phys_mem[paddr];
    }
    return 0; /* Fault handled in translate */
}

uint16_t mmu_read16(VM *vm, uint16_t addr) {
    uint32_t paddr1, paddr2;
    uint8_t low, high;
    
    /* We must translate both bytes separately in case of page cross */
    if (mmu_translate(vm, addr, ACCESS_READ, &paddr1)) {
        low = vm->mmu.phys_mem[paddr1];
    } else return 0;

    if (mmu_translate(vm, addr + 1, ACCESS_READ, &paddr2)) {
         high = vm->mmu.phys_mem[paddr2];
    } else return 0;

    return (high << 8) | low;
}

void mmu_write8(VM *vm, uint16_t addr, uint8_t val) {
    uint32_t paddr;
    if (mmu_translate(vm, addr, ACCESS_WRITE, &paddr)) {
        vm->mmu.phys_mem[paddr] = val;
    }
}

void mmu_write16(VM *vm, uint16_t addr, uint16_t val) {
    uint32_t paddr1, paddr2;
    /* Translate both checks first to ensure atomicity? 
       In real CPU, if second fails, first write might happen or not depending on arch (strict usually no).
       We will check both first.
    */
    if (!mmu_translate(vm, addr, ACCESS_WRITE, &paddr1)) return;
    if (!mmu_translate(vm, addr + 1, ACCESS_WRITE, &paddr2)) return;

    vm->mmu.phys_mem[paddr1] = (uint8_t)(val & 0xFF);
    vm->mmu.phys_mem[paddr2] = (uint8_t)(val >> 8);
}
