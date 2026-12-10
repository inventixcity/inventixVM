/* Host services for the sandbox runner.
 *
 * Nothing here reaches the host: there is no keyboard, window, debugger or
 * file system, and the clock is virtual. platform_ms advances one
 * millisecond per 1000 calls, and the interpreter calls it once per
 * instruction, so the guest timer at 0x0040 ticks every 16,000 instructions
 * and a run is fully determined by its input. */
#include "platform.h"

static uint64_t clock_calls;

uint64_t platform_ms(void) { return clock_calls++ / 1000; }
uint64_t platform_us(void) { return platform_ms() * 1000; }

/* A blocking read has no input to wait for, so it ends the run. */
int platform_key(bool wait) { return wait ? 3 : EOF; }

bool platform_edit(const char *filename) { (void)filename; return false; }
Display *display_open(void) { return NULL; }
bool display_blit(Display *display, const uint8_t pixels[FRAME_SIZE]) {
    (void)display; (void)pixels;
    return false;
}
void display_close(Display *display) { (void)display; }

void debugger_attach(VM *vm) { (void)vm; }

void vfs_init(VM *vm) { iv_zero(vm->files, sizeof(vm->files)); }
int16_t vfs_open(VM *vm, const char *filename, int mode) {
    (void)vm; (void)filename; (void)mode;
    return -VFS_ACCESS_DENIED;
}
void vfs_close(VM *vm, int16_t handle) { (void)vm; (void)handle; }
int16_t vfs_read(VM *vm, int16_t handle, uint16_t dest_addr, uint16_t length) {
    (void)vm; (void)handle; (void)dest_addr; (void)length;
    return -VFS_ACCESS_DENIED;
}
int16_t vfs_write(VM *vm, int16_t handle, uint16_t src_addr, uint16_t length) {
    (void)vm; (void)handle; (void)src_addr; (void)length;
    return -VFS_ACCESS_DENIED;
}
