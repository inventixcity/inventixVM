CC=gcc
CFLAGS=-O0 -std=c99 -Wall -Wextra -Iinclude
LDFLAGS=-lgdi32 -luser32
TARGET=inventix
SRC = src/main.c src/vm.c src/instructions.c src/interrupts.c src/assembler.c src/utils.c src/debugger.c src/vfs.c src/graphics.c src/shell.c src/jit.c src/mmu.c
OBJ=$(SRC:.c=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJ) $(LDFLAGS)


%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f src/*.o $(TARGET) $(TARGET).exe