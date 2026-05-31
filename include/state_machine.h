#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <pthread.h>

/*
 * 系统状态
 */
typedef enum {
    STATE_IDLE = 0,     // 空闲
    STATE_RUNNING,      // 运行
    STATE_ALARM,        // 告警
    STATE_FAULT         // 故障
} system_state_t;

/*
 * 系统事件
 */
typedef enum {
    EVENT_START = 0,    // 启动
    EVENT_STOP,         // 停止
    EVENT_RESET,        // 复位
    EVENT_ALARM,        // 告警
    EVENT_FAULT         // 故障
} system_event_t;

/*
 * 状态机对象
 *
 * lock：
 * 因为 TCP 线程、UART 线程都会操作状态机，
 * 所以必须用互斥锁保护 state。
 */
typedef struct {
    system_state_t state;
    pthread_mutex_t lock;
} state_machine_t;

int state_machine_init(state_machine_t *sm);
void state_machine_deinit(state_machine_t *sm);

system_state_t state_machine_get_state(state_machine_t *sm);
int state_machine_set_state(state_machine_t *sm, system_state_t new_state);
int state_machine_handle_event(state_machine_t *sm, system_event_t event);

const char *state_to_string(system_state_t state);
const char *event_to_string(system_event_t event);

#endif
