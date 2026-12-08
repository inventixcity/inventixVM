/* Host services for the WebAssembly build.
 *
 * The browser build has no JIT, no host files, no shell and no window: frames
 * are read straight out of video memory by the embedding page, the keyboard is
 * absent, and every file request is denied. */
#include "platform.h"
#include <emscripten.h>

uint64_t platform_ms(void) { return (uint64_t)emscripten_get_now(); }
uint64_t platform_us(void) { return (uint64_t)(emscripten_get_now() * 1000.0); }

/* There is no keyboard to block on, so a blocking read acts like Ctrl-C and
 * ends the run instead of spinning forever. */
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
