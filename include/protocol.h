#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "state_machine.h"

/*
 * protocol_cmd_type_t：
 * 表示一条输入命令解析后的类型。
 */
typedef enum {
    PROTO_CMD_NONE = 0,     // 有效命令，但不触发状态机事件，比如 TEMP:45
    PROTO_CMD_EVENT,        // 会触发状态机事件
    PROTO_CMD_STATUS,       // 查询状态
    PROTO_CMD_UNKNOWN       // 未知命令
} protocol_cmd_type_t;

/*
 * protocol_result_t：
 * 保存协议解析结果。
 */
typedef struct {
    protocol_cmd_type_t type;   // 命令类型
    system_event_t event;       // 如果 type 是 PROTO_CMD_EVENT，这里保存事件
    int has_temperature;        // 是否包含温度数据
    int temperature;            // 温度值
} protocol_result_t;

/*
 * 初始化解析结果。
 */
void protocol_result_init(protocol_result_t *result);

/*
 * 解析输入字符串。
 *
 * input:
 *   原始输入，比如 "start"、"RUN"、"TEMP:60"
 *
 * temp_threshold:
 *   温度报警阈值，比如 50
 *
 * result:
 *   解析结果
 *
 * 返回：
 *   0  解析成功
 *  -1  参数错误
 */
int protocol_parse(const char *input,
                   int temp_threshold,
                   protocol_result_t *result);

/*
 * 命令类型转字符串，方便写日志。
 */
const char *protocol_cmd_type_to_string(protocol_cmd_type_t type);

#endif
