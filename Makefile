.RECIPEPREFIX := >

CC ?= gcc
TARGET := industrial_terminal
BUILD_DIR := build

CFLAGS := -Wall -Wextra -g -I./include
LDFLAGS := -lpthread

SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SRC))
OUT := $(BUILD_DIR)/$(TARGET)

all: $(OUT)

$(OUT): $(OBJ)
>$(CC) $(OBJ) -o $@ $(LDFLAGS)

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
>$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
>mkdir -p $(BUILD_DIR)

clean:
>rm -rf $(BUILD_DIR)

run: all
>./$(OUT)

.PHONY: all clean run
