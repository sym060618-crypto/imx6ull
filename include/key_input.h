#ifndef KEY_INPUT_H
#define KEY_INPUT_H

#include "state_machine.h"

#include <pthread.h>
#include <stdbool.h>

#define KEY_INPUT_DEV_SIZE 128

typedef struct {
    int fd;
    bool running;
    bool started;
    pthread_t thread;
    char dev[KEY_INPUT_DEV_SIZE];

    /*
     * 给 protocol_parse 使用。
     * 虽然本地按键目前不会产生 TEMP 命令，
     * 但为了和 TCP/UART 统一，也把阈值传进 key_input 模块。
     */
    int temp_threshold;

    state_machine_t *sm;
} key_input_t;

int key_input_start(key_input_t *key,
                    const char *dev,
                    int temp_threshold,
                    state_machine_t *sm);

int key_input_stop(key_input_t *key);

#endif
