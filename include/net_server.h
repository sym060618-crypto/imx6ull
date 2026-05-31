#ifndef NET_SERVER_H
#define NET_SERVER_H

#include "state_machine.h"

#include <pthread.h>
#include <stdbool.h>

/*
 * TCP 网络服务对象
 */
typedef struct {
    int port;                  // TCP 监听端口
    int temp_threshold;        // 温度报警阈值，传给 protocol_parse 使用
    int listen_fd;             // 监听 socket
    volatile bool running;     // 网络线程运行标志
    bool started;              // 网络线程是否已经启动
    pthread_t thread;          // 网络线程 ID
    state_machine_t *sm;       // 指向状态机
} net_server_t;

/*
 * 启动 TCP 服务
 *
 * port:
 *   TCP 监听端口
 *
 * temp_threshold:
 *   温度报警阈值。
 *   TCP 收到 TEMP:60 这类命令时，也可以通过 protocol 模块触发告警。
 */
int net_server_start(net_server_t *server,
                     int port,
                     int temp_threshold,
                     state_machine_t *sm);

int net_server_stop(net_server_t *server);

#endif
