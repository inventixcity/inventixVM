#include "../include/inventix.h"
#include "../include/mmu.h"

/* 
 * Virtual File System
 * Maps 16-bit guest handles to host FILE pointers.
 */

void vfs_init(VM *vm) {
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        vm->files[i].active = false;
        vm->files[i].fp = NULL;
    }
}

int16_t vfs_open(VM *vm, const char *filename, int mode) {
    if (vm->no_host_fs) return -VFS_ACCESS_DENIED;
    /* Find free handle */
    int handle = -1;
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (!vm->files[i].active) {
            handle = i;
            break;
        }
    }
    
    if (handle == -1) return -1; /* Too many open files */
    
    const char *mode_str = "rb";
    if (mode == 0) mode_str = "rb";       /* Read Only */
    else if (mode == 1) mode_str = "wb";  /* Write (Truncate/Create) */
    else if (mode == 2) mode_str = "r+b"; /* Read/Write (Must Exist) */
    else if (mode == 3) mode_str = "a+b"; /* Append/Update */
    
    FILE *fp = fopen(filename, mode_str);
    if (!fp && mode == 2) {
        /* If r+b failed, maybe file doesn't exist? r+b doesn't create. */
        /* If user wanted RW and create, they might need w+b */
        fp = fopen(filename, "w+b");
    }
    else if (!fp && mode != 0) {
        /* Fallback for other write modes if simple open failed */
        fp = fopen(filename, "wb"); 
    }
    
    if (!fp) return -1;
    vm->files[handle].active = true;
    vm->files[handle].fp = fp;
    strncpy(vm->files[handle].path, filename, 255);
    snprintf(vm->files[handle].mode, sizeof(vm->files[handle].mode), "%s", mode_str);
    
    return (int16_t)handle;
}

void vfs_close(VM *vm, int16_t handle) {
    if (handle < 0 || handle >= MAX_OPEN_FILES) return;
    if (vm->files[handle].active) {
        fclose(vm->files[handle].fp);
        vm->files[handle].active = false;
        vm->files[handle].fp = NULL;
    }
}

int16_t vfs_read(VM *vm, int16_t handle, uint16_t dest_addr, uint16_t length) {
    if (vm->no_host_fs) return -VFS_ACCESS_DENIED;
    if (handle < 0 || handle >= MAX_OPEN_FILES) return -1;
    if (!vm->files[handle].active) return -1;
    
    /* Check memory bounds */
    if ((uint32_t)dest_addr + length > 0x10000) {
        length = 0x10000 - dest_addr; /* Truncate read to memory end */
    }
    
    uint8_t *temp = malloc(length);
    if (!temp) return -1;

    size_t bytes = fread(temp, 1, length, vm->files[handle].fp);
    
    for (size_t i = 0; i < bytes; i++) {
        mmu_write8(vm, dest_addr + i, temp[i]);
    }
    
    free(temp);
    return (int16_t)bytes;
}

int16_t vfs_write(VM *vm, int16_t handle, uint16_t src_addr, uint16_t length) {
    if (vm->no_host_fs) return -VFS_ACCESS_DENIED;
    if (handle < 0 || handle >= MAX_OPEN_FILES) return -1;
    if (!vm->files[handle].active) return -1;
    
    if ((uint32_t)src_addr + length > 0x10000) {
        length = 0x10000 - src_addr;
    }
    
    uint8_t *temp = malloc(length);
    if (!temp) return -1;

    for (size_t i = 0; i < length; i++) {
        temp[i] = mmu_read8(vm, src_addr + i);
    }

    size_t bytes = fwrite(temp, 1, length, vm->files[handle].fp);
    fflush(vm->files[handle].fp);
    
    free(temp);
    return (int16_t)bytes;
}
