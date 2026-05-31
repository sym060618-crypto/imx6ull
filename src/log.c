#include "log.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

/*
 * 日志文件指针
 */
static FILE *g_log_fp = NULL;

/*
 * 日志锁
 *
 * 因为 TCP 线程、UART 线程、device_ctrl 线程都可能同时写日志，
 * 所以这里加互斥锁，避免多线程写日志时内容混乱。
 */
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

static const char *level_to_string(log_level_t level)
{
    switch (level) {
    case LOG_INFO:
        return "INFO";
    case LOG_WARN:
        return "WARN";
    case LOG_ERROR:
        return "ERROR";
    default:
        return "UNKNOWN";
    }
}

int log_init(const char *path)
{
    if (path == NULL) {
        return -1;
    }

    /*
     * a 表示追加写入。
     * 程序重启后不会清空旧日志。
     */
    g_log_fp = fopen(path, "a");
    if (g_log_fp == NULL) {
        return -1;
    }

    return 0;
}

void log_close(void)
{
    pthread_mutex_lock(&g_log_lock);

    if (g_log_fp != NULL) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }

    pthread_mutex_unlock(&g_log_lock);
}

void log_write(log_level_t level, const char *fmt, ...)
{
    va_list args;
    time_t now;
    struct tm tm_now;
    char time_buf[64];

    if (fmt == NULL) {
        return;
    }

    pthread_mutex_lock(&g_log_lock);

    if (g_log_fp == NULL) {
        pthread_mutex_unlock(&g_log_lock);
        return;
    }

    now = time(NULL);
    localtime_r(&now, &tm_now);

    snprintf(time_buf,
             sizeof(time_buf),
             "%04d-%02d-%02d %02d:%02d:%02d",
             tm_now.tm_year + 1900,
             tm_now.tm_mon + 1,
             tm_now.tm_mday,
             tm_now.tm_hour,
             tm_now.tm_min,
             tm_now.tm_sec);

    fprintf(g_log_fp, "[%s][%s] ", time_buf, level_to_string(level));

    va_start(args, fmt);
    vfprintf(g_log_fp, fmt, args);
    va_end(args);

    fprintf(g_log_fp, "\n");

    /*
     * 立即刷新，方便你 cat log/runtime.log 看到最新内容。
     */
    fflush(g_log_fp);

    pthread_mutex_unlock(&g_log_lock);
}
