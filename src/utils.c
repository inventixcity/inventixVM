#include "../include/inventix.h"

void iv_zero(void *s, size_t n) {
    memset(s, 0, n);
}

void iv_copy(void *dest, const void *src, size_t n) {
    memcpy(dest, src, n);
}

void iv_printhex(void *ptr, size_t size) {
    unsigned char *p = (unsigned char *)ptr;
    for (size_t i = 0; i < size; i++) {
        printf("%02x ", p[i]);
        if ((i + 1) % 16 == 0) printf("\n");
    }
    printf("\n");
}

char* load_file(const char* filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        perror("Error opening file");
        return NULL;
    }
    
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    
    char *buffer = malloc(length + 1);
    if (!buffer) {
        fprintf(stderr, "Memory allocation failed\n");
        fclose(f);
        return NULL;
    }
    
    size_t read_bytes = fread(buffer, 1, length, f);
    buffer[read_bytes] = '\0';
    
    fclose(f);
    return buffer;
}
