#ifndef INVENTIX_PLATFORM_H
#define INVENTIX_PLATFORM_H

#include "inventix.h"

uint64_t platform_ms(void);
uint64_t platform_us(void);
int platform_key(bool wait);
bool platform_edit(const char *filename);
Display *display_open(void);
bool display_blit(Display *display, const uint8_t pixels[FRAME_SIZE]);
void display_close(Display *display);

#endif
