CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow -O2 -Iinclude
SANFLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -g

KERNEL_SRCS := \
	src/rtos_kernel.c \
	src/rtos_mutex.c \
	src/rtos_sem.c \
	src/rtos_queue.c \
	src/rtos_timer.c

BUILD_DIR := build

.PHONY: all test demo asan clean

all: $(BUILD_DIR)/test_pico_rtos $(BUILD_DIR)/mars_pathfinder_demo

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_pico_rtos: $(KERNEL_SRCS) tests/test_pico_rtos.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(KERNEL_SRCS) tests/test_pico_rtos.c -o $@

$(BUILD_DIR)/mars_pathfinder_demo: $(KERNEL_SRCS) examples/mars_pathfinder_demo.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(KERNEL_SRCS) examples/mars_pathfinder_demo.c -o $@

test: $(BUILD_DIR)/test_pico_rtos
	./$(BUILD_DIR)/test_pico_rtos

demo: $(BUILD_DIR)/mars_pathfinder_demo
	./$(BUILD_DIR)/mars_pathfinder_demo

asan: | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(SANFLAGS) $(KERNEL_SRCS) tests/test_pico_rtos.c -o $(BUILD_DIR)/test_asan
	./$(BUILD_DIR)/test_asan

clean:
	rm -rf $(BUILD_DIR)
