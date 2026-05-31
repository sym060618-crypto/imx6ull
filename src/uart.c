#include "uart.h"
#include "log.h"
#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

/*
 * 把整数波特率转换成 termios 需要的宏
 */
static speed_t baudrate_to_constant(int baudrate)
{
    switch (baudrate) {
    case 9600:
        return B9600;
    case 19200:
        return B19200;
    case 38400:
        return B38400;
    case 57600:
        return B57600;
    case 115200:
        return B115200;
#ifdef B230400
    case 230400:
        return B230400;
#endif
#ifdef B460800
    case 460800:
        return B460800;
#endif
#ifdef B921600
    case 921600:
        return B921600;
#endif
    default:
        return B115200;
    }
}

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
 * 打开串口设备
 */
static int uart_open_device(const char *dev)
{
    int fd;

    if (dev == NULL) {
        return -1;
    }

    fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        log_write(LOG_WARN,
                  "uart open %s failed: %s",
                  dev,
                  strerror(errno));
        return -1;
    }

    log_write(LOG_INFO, "uart open %s success", dev);

    return fd;
}

/*
 * 配置串口为 115200 8N1
 */
static int uart_configure(int fd, int baudrate)
{
    struct termios options;
    speed_t speed;

    if (tcgetattr(fd, &options) != 0) {
        log_write(LOG_ERROR, "tcgetattr failed: %s", strerror(errno));
        return -1;
    }

    speed = baudrate_to_constant(baudrate);

    if (cfsetispeed(&options, speed) != 0) {
        log_write(LOG_ERROR, "cfsetispeed failed: %s", strerror(errno));
        return -1;
    }

    if (cfsetospeed(&options, speed) != 0) {
        log_write(LOG_ERROR, "cfsetospeed failed: %s", strerror(errno));
        return -1;
    }

    options.c_cflag |= (CLOCAL | CREAD);

    options.c_cflag &= ~CSIZE;
    options.c_cflag |= CS8;

    options.c_cflag &= ~PARENB;
    options.c_cflag &= ~CSTOPB;

#ifdef CRTSCTS
    options.c_cflag &= ~CRTSCTS;
#endif

    /*
     * 原始模式相关设置
     */
    options.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
    options.c_iflag &= ~(IXON | IXOFF | IXANY);
    options.c_iflag &= ~(ICRNL | INLCR | IGNCR);
    options.c_oflag &= ~OPOST;

    /*
     * 配合 select 使用
     */
    options.c_cc[VMIN] = 0;
    options.c_cc[VTIME] = 0;

    tcflush(fd, TCIOFLUSH);

    if (tcsetattr(fd, TCSANOW, &options) != 0) {
        log_write(LOG_ERROR, "tcsetattr failed: %s", strerror(errno));
        return -1;
    }

    log_write(LOG_INFO,
              "uart configure success, baudrate=%d 8N1",
              baudrate);

    return 0;
}

/*
 * 对状态机应用事件
 */
static void uart_apply_event(uart_t *uart, system_event_t event)
{
    system_state_t state;

    if (uart == NULL || uart->sm == NULL) {
        return;
    }

    state_machine_handle_event(uart->sm, event);
    state = state_machine_get_state(uart->sm);

    log_write(LOG_INFO,
              "uart event %s, state -> %s",
              event_to_string(event),
              state_to_string(state));
}

/*
 * 处理一整行 UART 输入
 *
 * 以前：
 *   uart.c 自己判断 RUN/STOP/TEMP/FAULT
 *
 * 现在：
 *   uart.c 只负责收到一行数据
 *   真正解析交给 protocol_parse()
 */
static void uart_handle_line(uart_t *uart, char *line)
{
    protocol_result_t result;
    system_state_t state;

    if (uart == NULL || line == NULL) {
        return;
    }

    trim_string(line);

    if (line[0] == '\0') {
        return;
    }

    log_write(LOG_INFO, "uart recv: %s", line);

    if (protocol_parse(line, uart->temp_threshold, &result) != 0) {
        log_write(LOG_ERROR, "uart protocol_parse failed");
        return;
    }

    if (result.has_temperature) {
        log_write(LOG_INFO, "uart temperature=%d", result.temperature);
    }

    switch (result.type) {
    case PROTO_CMD_EVENT:
        /*
         * 协议解析出状态机事件
         */
        uart_apply_event(uart, result.event);
        break;

    case PROTO_CMD_STATUS:
        /*
         * UART 收到 status 时，不返回网络响应，只写日志。
         */
        state = state_machine_get_state(uart->sm);
        log_write(LOG_INFO,
                  "uart status query, state=%s",
                  state_to_string(state));
        break;

    case PROTO_CMD_NONE:
        /*
         * 有效输入，但不改变状态。
         *
         * 比如 TEMP:45 低于阈值。
         */
        if (result.has_temperature) {
            log_write(LOG_INFO,
                      "uart temperature normal, temp=%d threshold=%d",
                      result.temperature,
                      uart->temp_threshold);
        } else {
            log_write(LOG_INFO, "uart command parsed as NONE");
        }
        break;

    case PROTO_CMD_UNKNOWN:
    default:
        log_write(LOG_WARN, "unknown uart data: %s", line);
        break;
    }
}

/*
 * UART 接收线程
 */
static void *uart_thread(void *arg)
{
    uart_t *uart = (uart_t *)arg;
    char read_buf[128];
    char line_buf[UART_LINE_BUF_SIZE];
    size_t line_pos = 0;

    memset(line_buf, 0, sizeof(line_buf));

    log_write(LOG_INFO, "uart thread start");

    while (uart->running) {
        fd_set read_fds;
        struct timeval timeout;
        int ret;

        FD_ZERO(&read_fds);
        FD_SET(uart->fd, &read_fds);

        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        ret = select(uart->fd + 1,
                     &read_fds,
                     NULL,
                     NULL,
                     &timeout);

        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }

            log_write(LOG_ERROR,
                      "uart select failed: %s",
                      strerror(errno));
            break;
        }

        if (ret == 0) {
            continue;
        }

        if (FD_ISSET(uart->fd, &read_fds)) {
            ssize_t nread;
            size_t i;

            memset(read_buf, 0, sizeof(read_buf));

            nread = read(uart->fd, read_buf, sizeof(read_buf) - 1);

            if (nread < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                log_write(LOG_ERROR,
                          "uart read failed: %s",
                          strerror(errno));
                break;
            }

            if (nread == 0) {
                continue;
            }

            /*
             * 按 \n 或 \r 组装成一条完整命令。
             */
            for (i = 0; i < (size_t)nread; i++) {
                char ch = read_buf[i];

                if (ch == '\n' || ch == '\r') {
                    if (line_pos > 0) {
                        line_buf[line_pos] = '\0';
                        uart_handle_line(uart, line_buf);

                        line_pos = 0;
                        memset(line_buf, 0, sizeof(line_buf));
                    }

                    continue;
                }

                if (line_pos < sizeof(line_buf) - 1) {
                    line_buf[line_pos++] = ch;
                } else {
                    log_write(LOG_WARN, "uart line too long, discard");
                    line_pos = 0;
                    memset(line_buf, 0, sizeof(line_buf));
                }
            }
        }
    }

    log_write(LOG_INFO, "uart thread exit");

    return NULL;
}

int uart_start(uart_t *uart,
               const char *dev,
               int baudrate,
               int temp_threshold,
               state_machine_t *sm)
{
    int fd;

    if (uart == NULL || dev == NULL || sm == NULL) {
        return -1;
    }

    memset(uart, 0, sizeof(*uart));

    strncpy(uart->dev, dev, sizeof(uart->dev) - 1);
    uart->dev[sizeof(uart->dev) - 1] = '\0';

    uart->baudrate = baudrate;
    uart->temp_threshold = temp_threshold;
    uart->sm = sm;
    uart->fd = -1;
    uart->started = false;

    fd = uart_open_device(dev);
    if (fd < 0) {
        return -1;
    }

    uart->fd = fd;

    if (uart_configure(uart->fd, baudrate) != 0) {
        close(uart->fd);
        uart->fd = -1;
        return -1;
    }

    uart->running = true;

    if (pthread_create(&uart->thread, NULL, uart_thread, uart) != 0) {
        log_write(LOG_ERROR,
                  "pthread_create uart failed: %s",
                  strerror(errno));

        uart->running = false;
        close(uart->fd);
        uart->fd = -1;
        return -1;
    }

    uart->started = true;

    log_write(LOG_INFO,
              "uart start success, dev=%s baudrate=%d threshold=%d",
              uart->dev,
              uart->baudrate,
              uart->temp_threshold);

    return 0;
}

int uart_stop(uart_t *uart)
{
    if (uart == NULL) {
        return -1;
    }

    if (!uart->started) {
        return 0;
    }

    uart->running = false;

    pthread_join(uart->thread, NULL);

    if (uart->fd >= 0) {
        close(uart->fd);
        uart->fd = -1;
    }

    uart->started = false;

    log_write(LOG_INFO, "uart stop");

    return 0;
}
