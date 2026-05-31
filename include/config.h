#ifndef CONFIG_H
#define CONFIG_H

#define CONFIG_STRING_MAX 128

/*
 * app_config_t：
 * 保存整个程序的配置。
 */
typedef struct {
    int server_port;
    int enable_uart;
    char uart_dev[CONFIG_STRING_MAX];
    int uart_baudrate;
    int temp_alarm_threshold;
    char device_status_path[CONFIG_STRING_MAX];
    char log_file[CONFIG_STRING_MAX];
} app_config_t;

void config_set_default(app_config_t *cfg);
int config_load(const char *path, app_config_t *cfg);
void config_print(const app_config_t *cfg);

#endif
