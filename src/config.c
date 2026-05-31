#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * 去掉字符串前后空白字符
 */
static void trim_string(char *str)
{
    size_t len;
    size_t start = 0;
    size_t end;

    if (str == NULL) {
        return;
    }

    len = strlen(str);

    while (start < len && isspace((unsigned char)str[start])) {
        start++;
    }

    end = len;

    while (end > start && isspace((unsigned char)str[end - 1])) {
        end--;
    }

    if (start > 0) {
        memmove(str, str + start, end - start);
    }

    str[end - start] = '\0';
}

/*
 * 安全字符串复制，避免 strcpy 越界。
 */
static void safe_strcpy(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0 || src == NULL) {
        return;
    }

    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

/*
 * 默认配置。
 *
 * 配置文件不存在时，程序仍然能运行。
 */
void config_set_default(app_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }

    cfg->server_port = 9090;
    cfg->enable_uart = 1;
    safe_strcpy(cfg->uart_dev, sizeof(cfg->uart_dev), "/tmp/ttyIMX6ULL");
    cfg->uart_baudrate = 115200;
    cfg->temp_alarm_threshold = 50;
    safe_strcpy(cfg->device_status_path,
                sizeof(cfg->device_status_path),
                "./log/device_status.txt");
    safe_strcpy(cfg->log_file, sizeof(cfg->log_file), "./log/runtime.log");
}

/*
 * 根据 key=value 设置配置项。
 */
static void config_set_item(app_config_t *cfg,
                            const char *key,
                            const char *value)
{
    if (cfg == NULL || key == NULL || value == NULL) {
        return;
    }

    if (strcmp(key, "server_port") == 0) {
        cfg->server_port = atoi(value);
        return;
    }

    if (strcmp(key, "enable_uart") == 0) {
        cfg->enable_uart = atoi(value);
        return;
    }

    if (strcmp(key, "uart_dev") == 0) {
        safe_strcpy(cfg->uart_dev, sizeof(cfg->uart_dev), value);
        return;
    }

    if (strcmp(key, "uart_baudrate") == 0) {
        cfg->uart_baudrate = atoi(value);
        return;
    }

    if (strcmp(key, "temp_alarm_threshold") == 0) {
        cfg->temp_alarm_threshold = atoi(value);
        return;
    }

    if (strcmp(key, "device_status_path") == 0) {
        safe_strcpy(cfg->device_status_path,
                    sizeof(cfg->device_status_path),
                    value);
        return;
    }

    if (strcmp(key, "log_file") == 0) {
        safe_strcpy(cfg->log_file, sizeof(cfg->log_file), value);
        return;
    }
}

/*
 * 读取 config/app.conf
 */
int config_load(const char *path, app_config_t *cfg)
{
    FILE *fp;
    char line[256];

    if (path == NULL || cfg == NULL) {
        return -1;
    }

    config_set_default(cfg);

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    while (fgets(line, sizeof(line), fp) != NULL) {
        char *equal_pos;
        char *key;
        char *value;

        trim_string(line);

        if (line[0] == '\0') {
            continue;
        }

        if (line[0] == '#') {
            continue;
        }

        equal_pos = strchr(line, '=');
        if (equal_pos == NULL) {
            continue;
        }

        *equal_pos = '\0';

        key = line;
        value = equal_pos + 1;

        trim_string(key);
        trim_string(value);

        if (key[0] == '\0' || value[0] == '\0') {
            continue;
        }

        config_set_item(cfg, key, value);
    }

    fclose(fp);
    return 0;
}

void config_print(const app_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }

    printf("========== app config ==========\n");
    printf("server_port=%d\n", cfg->server_port);
    printf("enable_uart=%d\n", cfg->enable_uart);
    printf("uart_dev=%s\n", cfg->uart_dev);
    printf("uart_baudrate=%d\n", cfg->uart_baudrate);
    printf("temp_alarm_threshold=%d\n", cfg->temp_alarm_threshold);
    printf("device_status_path=%s\n", cfg->device_status_path);
    printf("log_file=%s\n", cfg->log_file);
    printf("================================\n");
}
