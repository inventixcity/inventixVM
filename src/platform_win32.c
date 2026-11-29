#include "platform.h"
#include <windows.h>
#include <conio.h>
#include <process.h>

uint64_t platform_ms(void) {
    return GetTickCount64();
}

uint64_t platform_us(void) {
    LARGE_INTEGER ticks, hz;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&ticks);
    /* Split the division so large tick counts cannot overflow. */
    return (uint64_t)(ticks.QuadPart / hz.QuadPart) * 1000000 +
           (uint64_t)(ticks.QuadPart % hz.QuadPart) * 1000000 / hz.QuadPart;
}

int platform_key(bool wait) {
    return wait || _kbhit() ? _getch() : EOF;
}

bool platform_edit(const char *filename) {
    /* The Windows CRT passes one command line to the child. */
    char quoted[260];
    if (strchr(filename, '"') || strlen(filename) + 3 > sizeof(quoted)) return false;
    snprintf(quoted, sizeof(quoted), "\"%s\"", filename);
    return _spawnlp(_P_WAIT, "notepad.exe", "notepad.exe", quoted, NULL) == 0;
}

struct Display {
    HWND window;
    BITMAPINFO info;
    uint32_t rgb[FRAME_SIZE];
};

Display *display_open(void) {
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = "InventixDisplay";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    Display *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect = {0, 0, FRAME_WIDTH * 8, FRAME_HEIGHT * 8};
    AdjustWindowRect(&rect, style, FALSE);
    d->window = CreateWindowExA(0, wc.lpszClassName, "Inventix VM Display",
        style | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top, NULL, NULL, wc.hInstance, NULL);
    if (!d->window) {
        free(d);
        return NULL;
    }
    d->info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    d->info.bmiHeader.biWidth = FRAME_WIDTH;
    d->info.bmiHeader.biHeight = -FRAME_HEIGHT;
    d->info.bmiHeader.biPlanes = 1;
    d->info.bmiHeader.biBitCount = 32;
    return d;
}

bool display_blit(Display *d, const uint8_t pixels[FRAME_SIZE]) {
    MSG msg;
    while (PeekMessage(&msg, d->window, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        if (!IsWindow(d->window)) return false;
    }
    for (int i = 0; i < FRAME_SIZE; i++) {
        uint8_t p = pixels[i];
        unsigned r = p & 0xe0, g = (p & 0x1c) << 3, b = (p & 3) << 6;
        r |= (r >> 3) | (r >> 6);
        g |= (g >> 3) | (g >> 6);
        b |= (b >> 2) | (b >> 4) | (b >> 6);
        d->rgb[i] = (r << 16) | (g << 8) | b;
    }
    HDC dc = GetDC(d->window);
    StretchDIBits(dc, 0, 0, FRAME_WIDTH * 8, FRAME_HEIGHT * 8,
                  0, 0, FRAME_WIDTH, FRAME_HEIGHT, d->rgb, &d->info, DIB_RGB_COLORS, SRCCOPY);
    GdiFlush();
    ReleaseDC(d->window, dc);
    return true;
}

void display_close(Display *d) {
    if (IsWindow(d->window)) DestroyWindow(d->window);
    free(d);
}
