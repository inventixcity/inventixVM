#include "platform.h"
#include "mmu.h"

void gpu_init(VM *vm) {
    if (vm->gpu.headless) {
        vm->gpu.enabled = true;
        return;
    }
    vm->gpu.display = display_open();
    vm->gpu.enabled = vm->gpu.display != NULL;
}

static void read_frame(VM *vm, uint8_t pixels[FRAME_SIZE]) {
    for (int i = 0; i < FRAME_SIZE; i++)
        pixels[i] = mmu_read8(vm, VIDEO_BASE + i);
}

void gpu_update(VM *vm) {
    if (!vm->gpu.display) return;
    uint8_t pixels[FRAME_SIZE];
    read_frame(vm, pixels);
    if (!display_blit(vm->gpu.display, pixels)) gpu_close(vm);
}

void gpu_present(VM *vm) {
    if (!vm->gpu.enabled) return;
    if (vm->gpu.frames) {
        uint8_t pixels[FRAME_SIZE];
        read_frame(vm, pixels);
        if (fwrite(pixels, 1, sizeof(pixels), vm->gpu.frames) != sizeof(pixels) ||
            fflush(vm->gpu.frames) != 0) {
            perror("Writing frame");
            vm->faulted = true;
            vm_stop(vm, "frame_error", 1);
            return;
        }
    } else if (vm->gpu.display) {
        gpu_update(vm);
        if (!vm->gpu.enabled) return;
    }
    vm->gpu.presents++;
}

void gpu_close(VM *vm) {
    if (vm->gpu.display) display_close(vm->gpu.display);
    vm->gpu.display = NULL;
    vm->gpu.enabled = false;
}
