#include "common.h"
#include "config.h"
#include "device_ctrl.h"
#include "key_input.h"
#include "log.h"
#include "net_server.h"
#include "state_machine.h"
#include "uart.h"

#include <signal.h>
#include <stdio.h>
#include <unistd.h>

/*
 * 主程序运行标志。
 */
static volatile int g_running = 1;

static void signal_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

int main(void)
{
    app_config_t cfg;
    state_machine_t sm;
    system_state_t current_state;
    net_server_t server;
    device_ctrl_t dev_ctrl;
    uart_t uart;
    key_input_t key_input;
    int uart_started = 0;
    int key_input_started = 0;

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    /*
     * 加载配置
     */
    if (config_load("config/app.conf", &cfg) != 0) {
        printf("warning: config/app.conf not found, use default config\n");
    }

    config_print(&cfg);

    /*
     * 初始化日志
     */
    if (log_init(cfg.log_file) != 0) {
        perror("log_init");
        return RET_ERR;
    }

    /*
     * 初始化状态机
     */
    if (state_machine_init(&sm) != 0) {
        perror("state_machine_init");
        log_close();
        return RET_ERR;
    }

    /*
     * 启动 TCP 网络模块。
     */
    if (net_server_start(&server,
                         cfg.server_port,
                         cfg.temp_alarm_threshold,
                         &sm) != 0) {
        perror("net_server_start");
        state_machine_deinit(&sm);
        log_close();
        return RET_ERR;
    }

    /*
     * 根据配置决定是否启用 UART。
     */
    if (cfg.enable_uart) {
        if (uart_start(&uart,
                       cfg.uart_dev,
                       cfg.uart_baudrate,
                       cfg.temp_alarm_threshold,
                       &sm) == 0) {
            uart_started = 1;
        } else {
            uart_started = 0;

            log_write(LOG_WARN,
                      "uart not started, dev=%s. tcp still works.",
                      cfg.uart_dev);

            printf("warning: uart not started, dev=%s\n", cfg.uart_dev);
            printf("tcp module still works\n");
        }
    } else {
        uart_started = 0;
        log_write(LOG_INFO, "uart disabled by config");
    }

    /*
     * 启动设备控制模拟输出模块。
     */
    if (device_ctrl_start(&dev_ctrl,
                          cfg.device_status_path,
                          &sm) != 0) {
        perror("device_ctrl_start");

        if (uart_started) {
            uart_stop(&uart);
        }

        net_server_stop(&server);
        state_machine_deinit(&sm);
        log_close();
        return RET_ERR;
    }

    /*
     * 启动本地按键输入模块。
     *
     * 现在 key_input 模块也接入 protocol：
     *   KEY_ENTER -> START -> protocol_parse() -> EVENT_START
     *
     * 后续新增按钮时：
     *   KEY_ESC -> STOP
     *   KEY_F   -> FAULT
     *   KEY_R   -> RESET
     */
    if (key_input_start(&key_input,
                        "/dev/input/event1",
                        cfg.temp_alarm_threshold,
                        &sm) == 0) {
        key_input_started = 1;
        log_write(LOG_INFO, "key input module started");
    } else {
        key_input_started = 0;

        log_write(LOG_WARN,
                  "key input not started, /dev/input/event1 unavailable");

        printf("warning: key input not started, /dev/input/event1 unavailable\n");
        printf("tcp/uart/device_ctrl modules still work\n");
    }

    current_state = state_machine_get_state(&sm);

    log_write(LOG_INFO, "%s start", APP_NAME);
    log_write(LOG_INFO, "initial state: %s", state_to_string(current_state));

    printf("%s start\n", APP_NAME);
    printf("current state: %s\n", state_to_string(current_state));
    printf("tcp server port: %d\n", cfg.server_port);

    if (cfg.enable_uart && uart_started) {
        printf("uart device: %s, baudrate: %d\n",
               cfg.uart_dev,
               cfg.uart_baudrate);
    } else if (cfg.enable_uart && !uart_started) {
        printf("uart module: configured but not started\n");
    } else {
        printf("uart module: disabled by config\n");
    }

    if (key_input_started) {
        printf("key input device: /dev/input/event1\n");
    } else {
        printf("key input module: not started\n");
    }

    printf("device status file: %s\n", cfg.device_status_path);
    printf("press Ctrl+C to quit\n");

    /*
     * main 主线程只负责程序生命周期。
     */
    while (g_running) {
        sleep(1);
    }

    /*
     * 按启动的反方向关闭模块。
     */
    if (key_input_started) {
        key_input_stop(&key_input);
    }

    device_ctrl_stop(&dev_ctrl);

    if (uart_started) {
        uart_stop(&uart);
    }

    net_server_stop(&server);

    current_state = state_machine_get_state(&sm);

    log_write(LOG_INFO,
              "%s exit, final state: %s",
              APP_NAME,
              state_to_string(current_state));

    state_machine_deinit(&sm);
    log_close();

    return RET_OK;
}
