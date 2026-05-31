#include "device_ctrl.h"
#include "log.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_DEVICE_STATUS_PATH "./log/device_status.txt"

typedef struct {
    const char *green_led;
    const char *yellow_led;
    const char *red_led;
    const char *buzzer;
    const char *relay;
    const char *desc;
} device_output_t;

/*
 * 根据状态机状态，生成模拟输出。
 */
static void make_output_by_state(system_state_t state,
                                 int alarm_phase,
                                 device_output_t *out)
{
    if (out == NULL) {
        return;
    }

    out->green_led = "OFF";
    out->yellow_led = "OFF";
    out->red_led = "OFF";
    out->buzzer = "OFF";
    out->relay = "OFF";
    out->desc = "UNKNOWN";

    switch (state) {
    case STATE_IDLE:
        out->green_led = "OFF";
        out->yellow_led = "OFF";
        out->red_led = "OFF";
        out->buzzer = "OFF";
        out->relay = "OFF";
        out->desc = "System idle, all outputs off";
        break;

    case STATE_RUNNING:
        out->green_led = "ON";
        out->yellow_led = "OFF";
        out->red_led = "OFF";
        out->buzzer = "OFF";
        out->relay = "ON";
        out->desc = "System running, relay enabled";
        break;

    case STATE_ALARM:
        out->green_led = "OFF";
        out->yellow_led = alarm_phase ? "ON" : "OFF";
        out->red_led = "OFF";
        out->buzzer = alarm_phase ? "ON" : "OFF";
        out->relay = "ON";
        out->desc = "System alarm, yellow LED and buzzer blinking";
        break;

    case STATE_FAULT:
        out->green_led = "OFF";
        out->yellow_led = "OFF";
        out->red_led = "ON";
        out->buzzer = "ON";
        out->relay = "OFF";
        out->desc = "System fault, relay disabled";
        break;

    default:
        out->green_led = "OFF";
        out->yellow_led = "OFF";
        out->red_led = "ON";
        out->buzzer = "ON";
        out->relay = "OFF";
        out->desc = "Unknown state, force fault output";
        break;
    }
}

static void get_time_string(char *buf, size_t size)
{
    time_t now;
    struct tm tm_now;

    if (buf == NULL || size == 0) {
        return;
    }

    now = time(NULL);
    localtime_r(&now, &tm_now);

    snprintf(buf,
             size,
             "%04d-%02d-%02d %02d:%02d:%02d",
             tm_now.tm_year + 1900,
             tm_now.tm_mon + 1,
             tm_now.tm_mday,
             tm_now.tm_hour,
             tm_now.tm_min,
             tm_now.tm_sec);
}

/*
 * 写入模拟设备状态文件。
 */
static int write_device_status_file(device_ctrl_t *ctrl,
                                    system_state_t state,
                                    const device_output_t *out)
{
    FILE *fp;
    char time_buf[64];

    if (ctrl == NULL || out == NULL) {
        return -1;
    }

    fp = fopen(ctrl->status_path, "w");
    if (fp == NULL) {
        log_write(LOG_ERROR,
                  "open device status file failed: %s",
                  ctrl->status_path);
        return -1;
    }

    get_time_string(time_buf, sizeof(time_buf));

    fprintf(fp, "APP=industrial_terminal\n");
    fprintf(fp, "UPDATE_TIME=%s\n", time_buf);
    fprintf(fp, "STATE=%s\n", state_to_string(state));
    fprintf(fp, "GREEN_LED=%s\n", out->green_led);
    fprintf(fp, "YELLOW_LED=%s\n", out->yellow_led);
    fprintf(fp, "RED_LED=%s\n", out->red_led);
    fprintf(fp, "BUZZER=%s\n", out->buzzer);
    fprintf(fp, "RELAY=%s\n", out->relay);
    fprintf(fp, "DESC=%s\n", out->desc);

    fclose(fp);
    return 0;
}

static void *device_ctrl_thread(void *arg)
{
    device_ctrl_t *ctrl = (device_ctrl_t *)arg;
    system_state_t state;
    system_state_t last_state = STATE_FAULT;
    int has_last_state = 0;
    int alarm_phase = 0;

    log_write(LOG_INFO, "device_ctrl thread start");

    while (ctrl->running) {
        device_output_t out;

        state = state_machine_get_state(ctrl->sm);

        if (!has_last_state || state != last_state) {
            log_write(LOG_INFO,
                      "device_ctrl state changed: %s -> %s",
                      has_last_state ? state_to_string(last_state) : "NONE",
                      state_to_string(state));

            last_state = state;
            has_last_state = 1;
        }

        /*
         * ALARM 状态下每秒翻转一次，用于模拟闪烁。
         * 非 ALARM 状态重置成 0，保证下一次进入 ALARM 时先 ON。
         */
        if (state == STATE_ALARM) {
            alarm_phase = !alarm_phase;
        } else {
            alarm_phase = 0;
        }

        make_output_by_state(state, alarm_phase, &out);
        write_device_status_file(ctrl, state, &out);

        sleep(1);
    }

    log_write(LOG_INFO, "device_ctrl thread exit");

    return NULL;
}

int device_ctrl_start(device_ctrl_t *ctrl,
                      const char *status_path,
                      state_machine_t *sm)
{
    if (ctrl == NULL || sm == NULL) {
        return -1;
    }

    memset(ctrl, 0, sizeof(*ctrl));

    ctrl->sm = sm;
    ctrl->running = true;
    ctrl->started = false;

    if (status_path == NULL) {
        status_path = DEFAULT_DEVICE_STATUS_PATH;
    }

    strncpy(ctrl->status_path, status_path, sizeof(ctrl->status_path) - 1);
    ctrl->status_path[sizeof(ctrl->status_path) - 1] = '\0';

    if (pthread_create(&ctrl->thread,
                       NULL,
                       device_ctrl_thread,
                       ctrl) != 0) {
        ctrl->running = false;
        log_write(LOG_ERROR, "pthread_create device_ctrl failed");
        return -1;
    }

    ctrl->started = true;

    log_write(LOG_INFO,
              "device_ctrl start success, status_path=%s",
              ctrl->status_path);

    return 0;
}

int device_ctrl_stop(device_ctrl_t *ctrl)
{
    if (ctrl == NULL) {
        return -1;
    }

    if (!ctrl->started) {
        return 0;
    }

    ctrl->running = false;

    pthread_join(ctrl->thread, NULL);

    ctrl->started = false;

    log_write(LOG_INFO, "device_ctrl stop");

    return 0;
}
