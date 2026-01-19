#include "../include/inventix.h"
#include "../include/mmu.h"
#include <windows.h>


LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch(msg) {
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        case WM_DESTROY:
            
            return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

void gpu_init(VM *vm, int width, int height, int scale) {
    vm->gpu.width = width;
    vm->gpu.height = height;
    vm->gpu.scale = scale;
    vm->gpu.enabled = true;
    vm->gpu.vram_start = 0xA000; /* Video RAM at 0xA000 */
    
    /* 1. Register Window Class */
    const char* class_name = "InventixDisplay";
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = class_name;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    
    RegisterClassA(&wc);
    
    /* 2. Create Window */
    HWND hwnd = CreateWindowExA(
        0, class_name, "Inventix VM Display",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 
        width * scale + 16, height * scale + 39, /* Approx window chrome padding */
        NULL, NULL, GetModuleHandle(NULL), NULL
    );
    
    vm->gpu.hwnd = (void*)hwnd;
    vm->gpu.hdc = (void*)GetDC(hwnd);
    
    /* 3. Setup Bitmap Info for fast blitting */
    BITMAPINFO *bmi = (BITMAPINFO*)malloc(sizeof(BITMAPINFO) + sizeof(uint32_t) * 256); /* Safe size */
    memset(bmi, 0, sizeof(BITMAPINFOHEADER));
    bmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi->bmiHeader.biWidth = width;
    bmi->bmiHeader.biHeight = -height; /* Negative for top-down */
    bmi->bmiHeader.biPlanes = 1;
    bmi->bmiHeader.biBitCount = 32;
    bmi->bmiHeader.biCompression = BI_RGB;
    
    vm->gpu.bmp_info = (void*)bmi;
    
    /* 4. Allocate Host Framebuffer (32-bit RGBA) */
    vm->gpu.framebuffer = (uint32_t*)malloc(width * height * sizeof(uint32_t));
}

void gpu_update(VM *vm) {
    if (!vm->gpu.enabled) return;
    
    /* Process Windows Messages (PeekMessage) */
    MSG msg;
    while (PeekMessage(&msg, (HWND)vm->gpu.hwnd, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        if (msg.message == WM_QUIT) {
            vm->gpu.enabled = false; /* Window closed by user */
            return;
        }
    }
    
    uint16_t vram_ptr = vm->gpu.vram_start;
    int pixels = vm->gpu.width * vm->gpu.height;
    
    for (int i = 0; i < pixels; i++) {
        uint8_t color_index = (uint8_t)mmu_read8(vm, (uint16_t)(vram_ptr + i));
        
        uint8_t r = (color_index & 0xE0);      /* RRR00000 */
        uint8_t g = (color_index & 0x1C) << 3; /* 000GGG00 -> 00GGG000 */
        uint8_t b = (color_index & 0x03) << 6; /* 000000BB -> BB000000 */
        
        /* Expand ranges for full brightness */
        r |= (r >> 3) | (r >> 6);
        g |= (g >> 3) | (g >> 6);
        b |= (b >> 2) | (b >> 4) | (b >> 6);
        
        vm->gpu.framebuffer[i] = (r << 16) | (g << 8) | b;
    }
    
    /* Blit to Window */
    StretchDIBits(
        (HDC)vm->gpu.hdc,
        0, 0, vm->gpu.width * vm->gpu.scale, vm->gpu.height * vm->gpu.scale,
        0, 0, vm->gpu.width, vm->gpu.height,
        vm->gpu.framebuffer,
        (BITMAPINFO*)vm->gpu.bmp_info,
        DIB_RGB_COLORS,
        SRCCOPY
    );
}

void gpu_close(VM *vm) {
    if (vm->gpu.enabled) {
        if (vm->gpu.framebuffer) free(vm->gpu.framebuffer);
        if (vm->gpu.bmp_info) free(vm->gpu.bmp_info);
        if (vm->gpu.hwnd && vm->gpu.hdc) ReleaseDC((HWND)vm->gpu.hwnd, (HDC)vm->gpu.hdc);
        if (vm->gpu.hwnd) DestroyWindow((HWND)vm->gpu.hwnd);
    }
}
