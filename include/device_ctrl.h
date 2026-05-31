#ifndef DEVICE_CTRL_H
#define DEVICE_CTRL_H

#include "state_machine.h"

#include <pthread.h>
#include <stdbool.h>

#define DEVICE_STATUS_PATH_MAX 128

typedef struct {
    volatile bool running;
    bool started;
    pthread_t thread;
    state_machine_t *sm;
    char status_path[DEVICE_STATUS_PATH_MAX];
} device_ctrl_t;

int device_ctrl_start(device_ctrl_t *ctrl,
                      const char *status_path,
                      state_machine_t *sm);

int device_ctrl_stop(device_ctrl_t *ctrl);

#endif
