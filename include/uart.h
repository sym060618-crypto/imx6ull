#ifndef UART_H
#define UART_H

#include "state_machine.h"

#include <pthread.h>
#include <stdbool.h>

#define UART_DEV_NAME_MAX 128
#define UART_LINE_BUF_SIZE 256

typedef struct {
    int fd;
    char dev[UART_DEV_NAME_MAX];
    int baudrate;
    int temp_threshold;
    volatile bool running;
    bool started;
    pthread_t thread;
    state_machine_t *sm;
} uart_t;

int uart_start(uart_t *uart,
               const char *dev,
               int baudrate,
               int temp_threshold,
               state_machine_t *sm);

int uart_stop(uart_t *uart);

#endif
