CC=gcc
CFLAGS=-O0 -std=c99 -Wall -Wextra -Iinclude
TARGET=inventix
SRC=src/main.c src/vm.c src/instructions.c src/interrupts.c src/assembler.c src/utils.c
OBJ=$(SRC:.c=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJ)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f src/*.o $(TARGET) $(TARGET).exe