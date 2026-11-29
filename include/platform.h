#ifndef INVENTIX_PLATFORM_H
#define INVENTIX_PLATFORM_H

#include "inventix.h"

uint64_t platform_ms(void);
int platform_key(bool wait);
Display *display_open(void);
bool display_blit(Display *display, const uint8_t pixels[FRAME_SIZE]);
void display_close(Display *display);

#endif
