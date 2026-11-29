#include "platform.h"
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

uint64_t platform_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

uint64_t platform_us(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

int platform_key(bool wait) {
    struct termios saved;
    if (tcgetattr(STDIN_FILENO, &saved) != 0) return wait ? getchar() : EOF;
    struct termios raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_iflag &= ~ICRNL;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return EOF;
    struct pollfd input = {STDIN_FILENO, POLLIN, 0};
    unsigned char key;
    int result = EOF;
    if (poll(&input, 1, wait ? -1 : 0) > 0 && read(STDIN_FILENO, &key, 1) == 1)
        result = key;
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    return result;
}

bool platform_edit(const char *filename) {
    extern char **environ;
    char *args[] = {"nano", "--", (char *)filename, NULL};
    pid_t child;
    if (posix_spawnp(&child, args[0], NULL, NULL, args, environ) != 0) return false;
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

Display *display_open(void) {
    fprintf(stderr, "Windowed display requires Windows.\n");
    return NULL;
}

bool display_blit(Display *display, const uint8_t pixels[FRAME_SIZE]) {
    (void)display;
    (void)pixels;
    return false;
}

void display_close(Display *display) {
    (void)display;
}
