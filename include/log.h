#ifndef LOG_H
#define LOG_H

/*
 * 日志等级
 */
typedef enum {
    LOG_INFO = 0,
    LOG_WARN,
    LOG_ERROR
} log_level_t;

/*
 * 初始化日志模块
 */
int log_init(const char *path);

/*
 * 关闭日志模块
 */
void log_close(void);

/*
 * 写日志
 */
void log_write(log_level_t level, const char *fmt, ...);

#endif
