#include "state_machine.h"

int state_machine_init(state_machine_t *sm)
{
    if (sm == NULL) {
        return -1;
    }

    sm->state = STATE_IDLE;

    if (pthread_mutex_init(&sm->lock, NULL) != 0) {
        return -1;
    }

    return 0;
}

void state_machine_deinit(state_machine_t *sm)
{
    if (sm == NULL) {
        return;
    }

    pthread_mutex_destroy(&sm->lock);
}

system_state_t state_machine_get_state(state_machine_t *sm)
{
    system_state_t current_state;

    if (sm == NULL) {
        return STATE_FAULT;
    }

    pthread_mutex_lock(&sm->lock);
    current_state = sm->state;
    pthread_mutex_unlock(&sm->lock);

    return current_state;
}

int state_machine_set_state(state_machine_t *sm, system_state_t new_state)
{
    if (sm == NULL) {
        return -1;
    }

    pthread_mutex_lock(&sm->lock);
    sm->state = new_state;
    pthread_mutex_unlock(&sm->lock);

    return 0;
}

/*
 * 状态机核心：
 *
 * 当前状态 + 输入事件 = 下一个状态
 */
int state_machine_handle_event(state_machine_t *sm, system_event_t event)
{
    if (sm == NULL) {
        return -1;
    }

    pthread_mutex_lock(&sm->lock);

    switch (sm->state) {
    case STATE_IDLE:
        if (event == EVENT_START) {
            sm->state = STATE_RUNNING;
        } else if (event == EVENT_ALARM) {
            sm->state = STATE_ALARM;
        } else if (event == EVENT_FAULT) {
            sm->state = STATE_FAULT;
        }
        break;

    case STATE_RUNNING:
        if (event == EVENT_STOP) {
            sm->state = STATE_IDLE;
        } else if (event == EVENT_ALARM) {
            sm->state = STATE_ALARM;
        } else if (event == EVENT_FAULT) {
            sm->state = STATE_FAULT;
        }
        break;

    case STATE_ALARM:
        if (event == EVENT_RESET) {
            sm->state = STATE_IDLE;
        } else if (event == EVENT_STOP) {
            sm->state = STATE_IDLE;
        } else if (event == EVENT_FAULT) {
            sm->state = STATE_FAULT;
        }
        break;

    case STATE_FAULT:
        if (event == EVENT_RESET) {
            sm->state = STATE_IDLE;
        }
        break;

    default:
        sm->state = STATE_FAULT;
        break;
    }

    pthread_mutex_unlock(&sm->lock);
    return 0;
}

const char *state_to_string(system_state_t state)
{
    switch (state) {
    case STATE_IDLE:
        return "IDLE";
    case STATE_RUNNING:
        return "RUNNING";
    case STATE_ALARM:
        return "ALARM";
    case STATE_FAULT:
        return "FAULT";
    default:
        return "UNKNOWN";
    }
}

const char *event_to_string(system_event_t event)
{
    switch (event) {
    case EVENT_START:
        return "START";
    case EVENT_STOP:
        return "STOP";
    case EVENT_RESET:
        return "RESET";
    case EVENT_ALARM:
        return "ALARM";
    case EVENT_FAULT:
        return "FAULT";
    default:
        return "UNKNOWN";
    }
}
