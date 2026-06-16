#include "key_input.h"
#include "log.h"
#include "protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

/*
 * 打开 input 设备。
 *
 * 例如：
 *   /dev/input/event2
 */
static int key_input_open_device(const char *dev)
{
    int fd;

    if (dev == NULL) {
        return -1;
    }

    fd = open(dev, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        log_write(LOG_ERROR,
                  "key input open %s failed: %s",
                  dev,
                  strerror(errno));
        return -1;
    }

    log_write(LOG_INFO, "key input open %s success", dev);

    return fd;
}

/*
 * 把 Linux input 按键码转换成协议命令字符串。
 *
 * 设备树中建议这样映射：
 *   KEY_ENTER -> START
 *   KEY_ESC   -> STOP
 *   KEY_F     -> FAULT
 *   KEY_R     -> RESET
 *
 * key_input 模块不直接决定状态机事件，
 * 而是先转换成协议命令，再交给 protocol_parse()。
 */
static const char *key_code_to_command(int code)
{
    switch (code) {
    case KEY_ENTER:
        return "START";

    case KEY_ESC:
        return "STOP";

    case KEY_F:
        return "FAULT";

    case KEY_R:
        return "RESET";

    default:
        return NULL;
    }
}

/*
 * 对状态机应用按键事件。
 *
 * 新流程：
 *   input_event 按键码
 *      -> key_code_to_command()
 *      -> protocol_parse()
 *      -> state_machine_handle_event()
 */
static void key_input_apply_event(key_input_t *key, int code, int value)
{
    const char *cmd;
    protocol_result_t result;
    system_state_t state;

    if (key == NULL || key->sm == NULL) {
        return;
    }

    /*
     * value:
     *   1 表示按下
     *   0 表示松开
     *   2 表示长按重复
     *
     * 本地按键只在“按下”的瞬间触发一次命令。
     */
    if (value != 1) {
        return;
    }

    cmd = key_code_to_command(code);
    if (cmd == NULL) {
        log_write(LOG_WARN, "unknown key code=%d value=%d", code, value);
        return;
    }

    log_write(LOG_INFO, "key command: %s", cmd);

    /*
     * 本地按键统一交给 protocol 模块解析。
     *
     * 这样 TCP、UART、本地按键都走同一套协议解析逻辑。
     */
    if (protocol_parse(cmd, key->temp_threshold, &result) != 0) {
        log_write(LOG_ERROR, "key protocol_parse failed, cmd=%s", cmd);
        return;
    }

    switch (result.type) {
    case PROTO_CMD_EVENT:
        state_machine_handle_event(key->sm, result.event);
        state = state_machine_get_state(key->sm);

        log_write(LOG_INFO,
                  "key event %s, state -> %s",
                  event_to_string(result.event),
                  state_to_string(state));
        break;

    case PROTO_CMD_STATUS:
        state = state_machine_get_state(key->sm);

        log_write(LOG_INFO,
                  "key status query, state=%s",
                  state_to_string(state));
        break;

    case PROTO_CMD_NONE:
        log_write(LOG_INFO, "key command parsed as NONE, cmd=%s", cmd);
        break;

    case PROTO_CMD_UNKNOWN:
    default:
        log_write(LOG_WARN, "unknown key command: %s", cmd);
        break;
    }
}

/*
 * 按键输入线程。
 *
 * 从 /dev/input/eventX 读取 struct input_event。
 */
static void *key_input_thread(void *arg)
{
    key_input_t *key = (key_input_t *)arg;
    struct input_event ev;

    log_write(LOG_INFO, "key_input thread start");

    while (key->running) {
        fd_set read_fds;
        struct timeval timeout;
        int ret;

        FD_ZERO(&read_fds);
        FD_SET(key->fd, &read_fds);

        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        ret = select(key->fd + 1,
                     &read_fds,
                     NULL,
                     NULL,
                     &timeout);

        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }

            log_write(LOG_ERROR,
                      "key input select failed: %s",
                      strerror(errno));
            break;
        }

        if (ret == 0) {
            continue;
        }

        if (FD_ISSET(key->fd, &read_fds)) {
            ssize_t nread;

            memset(&ev, 0, sizeof(ev));

            nread = read(key->fd, &ev, sizeof(ev));

            if (nread < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                log_write(LOG_ERROR,
                          "key input read failed: %s",
                          strerror(errno));
                break;
            }

            if (nread != sizeof(ev)) {
                continue;
            }

            if (ev.type == EV_KEY) {
                log_write(LOG_INFO,
                          "key input event: code=%d value=%d",
                          ev.code,
                          ev.value);

                key_input_apply_event(key, ev.code, ev.value);
            }
        }
    }

    log_write(LOG_INFO, "key_input thread exit");

    return NULL;
}

int key_input_start(key_input_t *key,
                    const char *dev,
                    int temp_threshold,
                    state_machine_t *sm)
{
    int fd;
    int ret;

    if (key == NULL || dev == NULL || sm == NULL) {
        return -1;
    }

    memset(key, 0, sizeof(*key));

    strncpy(key->dev, dev, sizeof(key->dev) - 1);
    key->dev[sizeof(key->dev) - 1] = '\0';

    key->fd = -1;
    key->sm = sm;
    key->temp_threshold = temp_threshold;
    key->running = false;
    key->started = false;

    fd = key_input_open_device(dev);
    if (fd < 0) {
        return -1;
    }

    key->fd = fd;
    key->running = true;

    ret = pthread_create(&key->thread,
                         NULL,
                         key_input_thread,
                         key);
    if (ret != 0) {
        log_write(LOG_ERROR,
                  "pthread_create key_input failed: %s",
                  strerror(ret));

        key->running = false;

        close(key->fd);
        key->fd = -1;

        return -1;
    }

    key->started = true;

    log_write(LOG_INFO,
              "key_input start success, dev=%s threshold=%d",
              key->dev,
              key->temp_threshold);

    return 0;
}

int key_input_stop(key_input_t *key)
{
    if (key == NULL) {
        return -1;
    }

    if (!key->started) {
        return 0;
    }

    key->running = false;

    pthread_join(key->thread, NULL);

    if (key->fd >= 0) {
        close(key->fd);
        key->fd = -1;
    }

    key->started = false;

    log_write(LOG_INFO, "key_input stop");

    return 0;
}
