CC = gcc
CFLAGS = -O2 -std=c99 -Wall -Wextra
CPPFLAGS += -Iinclude

ifeq ($(OS),Windows_NT)
PYTHON = python
PLATFORM = src/platform_win32.c
LDLIBS += -lgdi32 -luser32
EXE = .exe
else
PYTHON = python3
HOST_OS := $(shell uname -s)
ifeq ($(filter Linux Darwin,$(HOST_OS)),)
$(error Unsupported host $(HOST_OS))
endif
PLATFORM = src/platform_posix.c
CPPFLAGS += -D_POSIX_C_SOURCE=200809L
endif

TARGET = inventix$(EXE)
SRC = $(filter-out src/platform_%.c,$(wildcard src/*.c)) $(PLATFORM)
OBJ = $(SRC:.c=.o)

.PHONY: all clean test
all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

%.o: %.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

test: $(TARGET)
	$(PYTHON) tests/run.py

-include $(OBJ:.o=.d)

clean:
	$(RM) src/*.o src/*.d inventix inventix.exe
