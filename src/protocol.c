#include "protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/*
 * 去掉字符串前后的空白字符。
 *
 * 比如：
 * " start\n" -> "start"
 * "RUN\r\n"  -> "RUN"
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

void protocol_result_init(protocol_result_t *result)
{
    if (result == NULL) {
        return;
    }

    result->type = PROTO_CMD_UNKNOWN;
    result->event = EVENT_FAULT;
    result->has_temperature = 0;
    result->temperature = 0;
}

/*
 * protocol_parse：
 * 这是协议模块的核心函数。
 *
 * 它只负责：
 * 字符串 -> 解析结果
 *
 * 它不直接调用状态机。
 * 它不直接写 socket。
 * 它不直接读串口。
 */
int protocol_parse(const char *input,
                   int temp_threshold,
                   protocol_result_t *result)
{
    char cmd[128];
    int temp;

    if (input == NULL || result == NULL) {
        return -1;
    }

    protocol_result_init(result);

    /*
     * 复制一份 input。
     *
     * 原因：
     * trim_string 会修改字符串内容，
     * 不能直接修改外部传进来的 input。
     */
    strncpy(cmd, input, sizeof(cmd) - 1);
    cmd[sizeof(cmd) - 1] = '\0';

    trim_string(cmd);

    if (cmd[0] == '\0') {
        result->type = PROTO_CMD_NONE;
        return 0;
    }

    /*
     * start 和 RUN 都表示启动。
     *
     * TCP 常用 start
     * UART 常用 RUN
     */
    if (strcasecmp(cmd, "start") == 0 ||
        strcasecmp(cmd, "RUN") == 0) {
        result->type = PROTO_CMD_EVENT;
        result->event = EVENT_START;
        return 0;
    }

    /*
     * stop 和 STOP 都表示停止。
     */
    if (strcasecmp(cmd, "stop") == 0) {
        result->type = PROTO_CMD_EVENT;
        result->event = EVENT_STOP;
        return 0;
    }

    /*
     * reset 和 RESET 都表示复位。
     */
    if (strcasecmp(cmd, "reset") == 0) {
        result->type = PROTO_CMD_EVENT;
        result->event = EVENT_RESET;
        return 0;
    }

    /*
     * alarm 和 ALARM 都表示告警。
     */
    if (strcasecmp(cmd, "alarm") == 0) {
        result->type = PROTO_CMD_EVENT;
        result->event = EVENT_ALARM;
        return 0;
    }

    /*
     * fault 和 FAULT 都表示故障。
     */
    if (strcasecmp(cmd, "fault") == 0) {
        result->type = PROTO_CMD_EVENT;
        result->event = EVENT_FAULT;
        return 0;
    }

    /*
     * status 查询状态。
     *
     * 主要给 TCP 使用。
     * UART 收到 status 也能识别，只是 uart.c 后面可以选择只写日志。
     */
    if (strcasecmp(cmd, "status") == 0) {
        result->type = PROTO_CMD_STATUS;
        return 0;
    }

    /*
     * TEMP:60
     *
     * 温度数据。
     * 如果温度 >= 阈值，则触发 EVENT_ALARM。
     * 如果温度 < 阈值，则只是有效数据，不改变状态。
     */
    if (strncasecmp(cmd, "TEMP:", 5) == 0) {
        if (sscanf(cmd + 5, "%d", &temp) == 1) {
            result->has_temperature = 1;
            result->temperature = temp;

            if (temp >= temp_threshold) {
                result->type = PROTO_CMD_EVENT;
                result->event = EVENT_ALARM;
            } else {
                result->type = PROTO_CMD_NONE;
            }

            return 0;
        }

        result->type = PROTO_CMD_UNKNOWN;
        return 0;
    }

    /*
     * 其他内容全部认为未知命令。
     */
    result->type = PROTO_CMD_UNKNOWN;
    return 0;
}

const char *protocol_cmd_type_to_string(protocol_cmd_type_t type)
{
    switch (type) {
    case PROTO_CMD_NONE:
        return "NONE";
    case PROTO_CMD_EVENT:
        return "EVENT";
    case PROTO_CMD_STATUS:
        return "STATUS";
    case PROTO_CMD_UNKNOWN:
        return "UNKNOWN";
    default:
        return "INVALID";
    }
}
