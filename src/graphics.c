#include "platform.h"
#include "mmu.h"

void gpu_init(VM *vm) {
    vm->gpu.display = display_open();
    vm->gpu.enabled = vm->gpu.display != NULL;
}

void gpu_update(VM *vm) {
    if (!vm->gpu.enabled) return;
    uint8_t pixels[FRAME_SIZE];
    for (int i = 0; i < FRAME_SIZE; i++)
        pixels[i] = mmu_read8(vm, VIDEO_BASE + i);
    if (!display_blit(vm->gpu.display, pixels)) gpu_close(vm);
}

void gpu_close(VM *vm) {
    if (vm->gpu.display) display_close(vm->gpu.display);
    vm->gpu.display = NULL;
    vm->gpu.enabled = false;
}
