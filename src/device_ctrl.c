#include "device_ctrl.h"
#include "log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#define DEFAULT_DEVICE_STATUS_PATH "./log/device_status.txt"

#define GREEN_LED_BRIGHTNESS     "/sys/class/leds/green-led/brightness"
#define YELLOW_LED_BRIGHTNESS    "/sys/class/leds/yellow-led/brightness"
#define RED_LED_BRIGHTNESS       "/sys/class/leds/red-led/brightness"

/*
 * PWM1 对应你现在开发板上的：
 * /sys/class/pwm/pwmchip0/pwm0
 *
 * 硬件临时接法：
 * 3.3V -> 电阻 -> LED 正极
 * LED 负极 -> JP6-13(PWM1_OUT)
 *
 * 这是低电平有效接法：
 * PWM 输出低电平 -> LED 亮
 * PWM 输出高电平 -> LED 灭
 */
#define BUZZER_PWM_EXPORT        "/sys/class/pwm/pwmchip0/export"
#define BUZZER_PWM_DIR           "/sys/class/pwm/pwmchip0/pwm0"
#define BUZZER_PWM_ENABLE        "/sys/class/pwm/pwmchip0/pwm0/enable"
#define BUZZER_PWM_PERIOD        "/sys/class/pwm/pwmchip0/pwm0/period"
#define BUZZER_PWM_DUTY          "/sys/class/pwm/pwmchip0/pwm0/duty_cycle"
#define BUZZER_PWM_POLARITY      "/sys/class/pwm/pwmchip0/pwm0/polarity"

/*
 * LED 呼吸灯参数：
 * period = 1000000ns = 1kHz
 * step   = 50000ns
 * tick   = 50000us = 50ms
 */
#define BUZZER_PWM_PERIOD_NS     1000000
#define BUZZER_PWM_STEP_NS       50000
#define DEVICE_CTRL_TICK_US      50000

typedef struct {
    const char *green_led;
    const char *yellow_led;
    const char *red_led;
    const char *buzzer;
    const char *relay;
    const char *desc;
} device_output_t;

/*
 * 呼吸灯当前 duty 和变化方向。
 *
 * 低电平有效时：
 * duty 越大 -> 高电平时间越长 -> LED 越暗
 * duty 越小 -> 低电平时间越长 -> LED 越亮
 */
static int g_buzzer_pwm_duty = BUZZER_PWM_PERIOD_NS;
static int g_buzzer_pwm_direction = -1;

/*
 * 根据状态机状态，生成输出意图。
 *
 * 注意：
 * 这个函数只负责“描述应该输出什么”，不直接操作硬件。
 * 真正操作 LED 的是 apply_led_outputs()。
 * 真正操作 PWM 的是 buzzer_pwm_xxx()。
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
            out->buzzer = "OFF";
            out->relay = "ON";
            out->desc = "System alarm, yellow LED blinking";
            break;

        case STATE_FAULT:
            out->green_led = "OFF";
            out->yellow_led = "OFF";
            out->red_led = "ON";
            out->buzzer = "ON";
            out->relay = "OFF";
            out->desc = "System fault, relay disabled, buzzer enabled";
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

/*
 * 向一个 sysfs 文件写字符串。
 *
 * 例如：
 * write_text_file("/sys/class/leds/red-led/brightness", "1");
 * 等价于：
 * echo 1 > /sys/class/leds/red-led/brightness
 */
static int write_text_file(const char *path, const char *text)
{
    int fd;
    ssize_t ret;

    if (path == NULL || text == NULL) {
        return -1;
    }

    fd = open(path, O_WRONLY);
    if (fd < 0) {
        log_write(LOG_ERROR,
            "open %s failed: %s",
            path,
            strerror(errno));
        return -1;
    }

    ret = write(fd, text, strlen(text));
    close(fd);

    if (ret < 0) {
        log_write(LOG_ERROR,
            "write %s failed: %s",
            path,
            strerror(errno));
        return -1;
    }

    return 0;
}

/*
 * 向 sysfs 文件写整数。
 *
 * 例如：
 * write_int_file(BUZZER_PWM_DUTY, 500000);
 * 等价于：
 * echo 500000 > /sys/class/pwm/pwmchip0/pwm0/duty_cycle
 */
static int write_int_file(const char *path, int value)
{
    char buf[32];

    snprintf(buf, sizeof(buf), "%d", value);
    return write_text_file(path, buf);
}

/*
 * 判断路径是否存在。
 *
 * PWM 的 pwm0 目录不是开机就一定存在，
 * 需要 echo 0 > export 之后才会出现。
 */
static int path_exists(const char *path)
{
    struct stat st;

    if (path == NULL) {
        return 0;
    }

    return stat(path, &st) == 0;
}

/*
 * 如果 pwm0 没有导出，就自动导出。
 *
 * 对应 shell：
 * echo 0 > /sys/class/pwm/pwmchip0/export
 */
static void pwm_export_if_needed(void)
{
    if (path_exists(BUZZER_PWM_DIR)) {
        return;
    }

    write_text_file(BUZZER_PWM_EXPORT, "0");

    /*
     * 给内核一点时间创建 pwm0 目录。
     */
    usleep(10000);
}

/*
 * 初始化 PWM。
 *
 * 低电平有效 LED/蜂鸣器的关闭方式：
 * duty_cycle = period
 * 也就是 100% 高电平。
 */
static void buzzer_pwm_init(void)
{
    pwm_export_if_needed();

    if (!path_exists(BUZZER_PWM_DIR)) {
        log_write(LOG_ERROR, "pwm dir not found: %s", BUZZER_PWM_DIR);
        return;
    }

    /*
     * 修改 period、polarity 前先关闭 PWM。
     */
    write_text_file(BUZZER_PWM_ENABLE, "0");

    /*
     * 如果 polarity 文件存在，就设置成 normal。
     * normal 下 duty_cycle 表示高电平时间。
     */
    if (path_exists(BUZZER_PWM_POLARITY)) {
        write_text_file(BUZZER_PWM_POLARITY, "normal");
    }

    write_int_file(BUZZER_PWM_PERIOD, BUZZER_PWM_PERIOD_NS);
    write_int_file(BUZZER_PWM_DUTY, BUZZER_PWM_PERIOD_NS);

    /*
     * enable = 1，并且 duty = period。
     * 这时输出 100% 高电平，低电平有效 LED/蜂鸣器关闭。
     */
    write_text_file(BUZZER_PWM_ENABLE, "1");

    g_buzzer_pwm_duty = BUZZER_PWM_PERIOD_NS;
    g_buzzer_pwm_direction = -1;
}

/*
 * 关闭低电平有效 LED/蜂鸣器。
 *
 * 这里不直接 enable=0，而是保持 100% 高电平。
 * 原因：
 * 有些平台 PWM disable 后，引脚电平不一定稳定保持高电平。
 * 低电平有效设备遇到低电平就可能误亮/误响。
 */
static void buzzer_pwm_off(void)
{
    if (!path_exists(BUZZER_PWM_DIR)) {
        return;
    }

    write_int_file(BUZZER_PWM_DUTY, BUZZER_PWM_PERIOD_NS);
    write_text_file(BUZZER_PWM_ENABLE, "1");

    g_buzzer_pwm_duty = BUZZER_PWM_PERIOD_NS;
    g_buzzer_pwm_direction = -1;
}

/*
 * 执行呼吸灯的一小步。
 *
 * 这个函数不是死循环。
 * 每调用一次，只改变一次 duty_cycle。
 *
 * device_ctrl_thread() 每 50ms 调用一次，
 * 所以 LED 就会慢慢变亮、慢慢变暗。
 */
static void buzzer_pwm_breath_step(void)
{
    if (!path_exists(BUZZER_PWM_DIR)) {
        buzzer_pwm_init();
    }

    if (!path_exists(BUZZER_PWM_DIR)) {
        return;
    }

    write_int_file(BUZZER_PWM_DUTY, g_buzzer_pwm_duty);
    write_text_file(BUZZER_PWM_ENABLE, "1");

    g_buzzer_pwm_duty += g_buzzer_pwm_direction * BUZZER_PWM_STEP_NS;

    if (g_buzzer_pwm_duty <= 0) {
        g_buzzer_pwm_duty = 0;
        g_buzzer_pwm_direction = 1;
    } else if (g_buzzer_pwm_duty >= BUZZER_PWM_PERIOD_NS) {
        g_buzzer_pwm_duty = BUZZER_PWM_PERIOD_NS;
        g_buzzer_pwm_direction = -1;
    }
}

/*
 * 设置 LED 亮灭。
 *
 * on = 1 -> 写 1
 * on = 0 -> 写 0
 */
static void led_set(const char *path, int on)
{
    write_text_file(path, on ? "1" : "0");
}

/*
 * 把 "ON" / "OFF" 字符串转换成 1 / 0。
 */
static int output_is_on(const char *value)
{
    return value != NULL && strcmp(value, "ON") == 0;
}

/*
 * 把输出意图真正应用到三色 LED。
 *
 * 注意：
 * 这里只有 green/yellow/red。
 * PWM 蜂鸣器不要放在这里，因为 PWM 不是简单的亮灭，
 * FAULT 状态下需要不断改变 duty_cycle。
 */
static void apply_led_outputs(const device_output_t *out)
{
    if (out == NULL) {
        return;
    }

    led_set(GREEN_LED_BRIGHTNESS, output_is_on(out->green_led));
    led_set(YELLOW_LED_BRIGHTNESS, output_is_on(out->yellow_led));
    led_set(RED_LED_BRIGHTNESS, output_is_on(out->red_led));
}

/*
 * 关闭三色 LED。
 */
static void turn_off_all_leds(void)
{
    led_set(GREEN_LED_BRIGHTNESS, 0);
    led_set(YELLOW_LED_BRIGHTNESS, 0);
    led_set(RED_LED_BRIGHTNESS, 0);
}

/*
 * 获取当前时间字符串，用于写入 device_status.txt。
 */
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
 * 写入设备状态文件。
 *
 * 这个文件只是给人看或者给上位机读取。
 * 真正的硬件控制不在这里做。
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

/*
 * device_ctrl 线程。
 *
 * 功能：
 * 1. 周期性读取状态机当前状态
 * 2. 根据状态控制三色 LED
 * 3. ALARM 状态下让黄灯每 1 秒闪一次
 * 4. FAULT 状态下启动 PWM 呼吸灯
 * 5. 非 FAULT 状态下关闭 PWM 呼吸灯
 * 6. 周期性写 device_status.txt
 */
static void *device_ctrl_thread(void *arg)
{
    device_ctrl_t *ctrl = (device_ctrl_t *)arg;
    system_state_t state;
    system_state_t last_state = STATE_FAULT;
    int has_last_state = 0;
    int alarm_phase = 0;
    int tick = 0;

    log_write(LOG_INFO, "device_ctrl thread start");

    /*
     * 初始化 PWM，并让低电平有效 LED/蜂鸣器处于关闭状态。
     */
    buzzer_pwm_init();
    buzzer_pwm_off();

    while (ctrl->running) {
        device_output_t out;
        int state_changed = 0;

        state = state_machine_get_state(ctrl->sm);

        if (!has_last_state || state != last_state) {
            log_write(LOG_INFO,
                "device_ctrl state changed: %s -> %s",
                has_last_state ? state_to_string(last_state) : "NONE",
                state_to_string(state));

            last_state = state;
            has_last_state = 1;
            state_changed = 1;
        }

        /*
         * 当前循环周期是 50ms。
         * 20 次循环约等于 1 秒。
         *
         * ALARM 状态下，每 1 秒翻转一次 alarm_phase，
         * 只用于黄灯闪烁。
         */
        if (state == STATE_ALARM) {
            if (tick % 20 == 0) {
                alarm_phase = !alarm_phase;
            }
        } else {
            alarm_phase = 0;
        }

        make_output_by_state(state, alarm_phase, &out);

        /*
         * 三色 LED 按状态输出。
         */
        apply_led_outputs(&out);

        /*
         * 呼吸灯本质上是临时代替无源蜂鸣器。
         * 只有 FAULT 状态才启动。
         */
        if (state == STATE_FAULT) {
            buzzer_pwm_breath_step();
        } else {
            buzzer_pwm_off();
        }

        /*
         * device_status.txt 不要 50ms 写一次。
         * 状态变化时写一次，或者每 1 秒写一次。
         */
        if (state_changed || tick % 20 == 0) {
            write_device_status_file(ctrl, state, &out);
        }

        tick++;
        if (tick >= 1000000) {
            tick = 0;
        }

        usleep(DEVICE_CTRL_TICK_US);

    }

    buzzer_pwm_off();
    turn_off_all_leds();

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

