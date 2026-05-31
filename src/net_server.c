#include "net_server.h"
#include "log.h"
#include "protocol.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define NET_SERVER_BACKLOG 5
#define NET_SERVER_BUF_SIZE 128

/*
 * 去掉字符串前后的空白字符。
 *
 * 虽然 protocol_parse 内部也会 trim，
 * 但这里先 trim 一次，方便日志显示更干净。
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
 * TCP 回复一行文本
 */
static int send_response(int client_fd, const char *response)
{
    if (response == NULL) {
        return -1;
    }

    if (send(client_fd, response, strlen(response), 0) < 0) {
        return -1;
    }

    if (send(client_fd, "\n", 1, 0) < 0) {
        return -1;
    }

    return 0;
}

/*
 * 处理 TCP 客户端发来的命令
 *
 * 以前：
 *   net_server.c 自己判断 start/stop/fault/status
 *
 * 现在：
 *   net_server.c 只负责收发数据
 *   真正的命令解析交给 protocol_parse()
 */
static int handle_command(net_server_t *server, int client_fd, char *cmd)
{
    protocol_result_t result;
    system_state_t state;
    char response[64];

    if (server == NULL || server->sm == NULL || cmd == NULL) {
        return -1;
    }

    trim_string(cmd);

    log_write(LOG_INFO, "tcp recv cmd: %s", cmd);

    /*
     * 统一协议解析
     */
    if (protocol_parse(cmd, server->temp_threshold, &result) != 0) {
        log_write(LOG_ERROR, "protocol_parse failed");
        return send_response(client_fd, "ERROR");
    }

    /*
     * 如果命令里带温度，比如 TEMP:60，记录温度值。
     */
    if (result.has_temperature) {
        log_write(LOG_INFO, "tcp temperature=%d", result.temperature);
    }

    switch (result.type) {
    case PROTO_CMD_STATUS:
        /*
         * 查询当前状态
         */
        state = state_machine_get_state(server->sm);

        snprintf(response,
                 sizeof(response),
                 "STATE:%s",
                 state_to_string(state));

        return send_response(client_fd, response);

    case PROTO_CMD_EVENT:
        /*
         * 触发状态机事件
         */
        state_machine_handle_event(server->sm, result.event);
        state = state_machine_get_state(server->sm);

        log_write(LOG_INFO,
                  "tcp event %s, state -> %s",
                  event_to_string(result.event),
                  state_to_string(state));

        return send_response(client_fd, "OK");

    case PROTO_CMD_NONE:
        /*
         * 有效命令，但不改变状态。
         *
         * 例如：
         * TEMP:45 低于阈值，只记录温度，不触发 ALARM。
         */
        if (result.has_temperature) {
            log_write(LOG_INFO,
                      "tcp temperature normal, temp=%d threshold=%d",
                      result.temperature,
                      server->temp_threshold);
        } else {
            log_write(LOG_INFO, "tcp command parsed as NONE");
        }

        return send_response(client_fd, "OK");

    case PROTO_CMD_UNKNOWN:
    default:
        log_write(LOG_WARN, "unknown tcp cmd: %s", cmd);
        return send_response(client_fd, "ERROR");
    }
}

/*
 * TCP 网络线程
 */
static void *net_server_thread(void *arg)
{
    net_server_t *server = (net_server_t *)arg;
    struct sockaddr_in server_addr;
    int opt = 1;

    /*
     * 创建 TCP socket
     */
    server->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server->listen_fd < 0) {
        log_write(LOG_ERROR, "socket failed: %s", strerror(errno));
        return NULL;
    }

    /*
     * 允许端口快速复用
     */
    setsockopt(server->listen_fd,
               SOL_SOCKET,
               SO_REUSEADDR,
               &opt,
               sizeof(opt));

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(server->port);

    /*
     * INADDR_ANY：
     * 监听本机所有网卡 IP。
     *
     * Ubuntu 测试时：
     *   127.0.0.1:9090
     *
     * 上板后：
     *   192.168.100.2:9090
     */
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server->listen_fd,
             (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0) {
        log_write(LOG_ERROR, "bind failed: %s", strerror(errno));
        close(server->listen_fd);
        server->listen_fd = -1;
        return NULL;
    }

    if (listen(server->listen_fd, NET_SERVER_BACKLOG) < 0) {
        log_write(LOG_ERROR, "listen failed: %s", strerror(errno));
        close(server->listen_fd);
        server->listen_fd = -1;
        return NULL;
    }

    log_write(LOG_INFO,
              "tcp server start, port=%d threshold=%d",
              server->port,
              server->temp_threshold);

    while (server->running) {
        fd_set read_fds;
        struct timeval timeout;
        int ret;

        FD_ZERO(&read_fds);
        FD_SET(server->listen_fd, &read_fds);

        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        ret = select(server->listen_fd + 1,
                     &read_fds,
                     NULL,
                     NULL,
                     &timeout);

        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }

            log_write(LOG_ERROR, "select failed: %s", strerror(errno));
            break;
        }

        if (ret == 0) {
            continue;
        }

        if (FD_ISSET(server->listen_fd, &read_fds)) {
            struct sockaddr_in client_addr;
            socklen_t client_len = sizeof(client_addr);
            int client_fd;
            char buf[NET_SERVER_BUF_SIZE];

            client_fd = accept(server->listen_fd,
                               (struct sockaddr *)&client_addr,
                               &client_len);

            if (client_fd < 0) {
                log_write(LOG_WARN, "accept failed: %s", strerror(errno));
                continue;
            }

            log_write(LOG_INFO,
                      "client connected: %s:%d",
                      inet_ntoa(client_addr.sin_addr),
                      ntohs(client_addr.sin_port));

            memset(buf, 0, sizeof(buf));

            /*
             * 第一版：
             * 一个 TCP 连接处理一条命令，然后关闭。
             */
            ret = recv(client_fd, buf, sizeof(buf) - 1, 0);
            if (ret > 0) {
                buf[ret] = '\0';
                handle_command(server, client_fd, buf);
            } else if (ret == 0) {
                log_write(LOG_WARN, "client closed connection");
            } else {
                log_write(LOG_WARN, "recv failed: %s", strerror(errno));
            }

            close(client_fd);
        }
    }

    if (server->listen_fd >= 0) {
        close(server->listen_fd);
        server->listen_fd = -1;
    }

    log_write(LOG_INFO, "tcp server exit");

    return NULL;
}

int net_server_start(net_server_t *server,
                     int port,
                     int temp_threshold,
                     state_machine_t *sm)
{
    if (server == NULL || sm == NULL) {
        return -1;
    }

    memset(server, 0, sizeof(*server));

    server->port = port;
    server->temp_threshold = temp_threshold;
    server->listen_fd = -1;
    server->running = true;
    server->started = false;
    server->sm = sm;

    if (pthread_create(&server->thread,
                       NULL,
                       net_server_thread,
                       server) != 0) {
        server->running = false;
        log_write(LOG_ERROR, "pthread_create net_server failed");
        return -1;
    }

    server->started = true;

    return 0;
}

int net_server_stop(net_server_t *server)
{
    if (server == NULL) {
        return -1;
    }

    if (!server->started) {
        return 0;
    }

    server->running = false;

    if (server->listen_fd >= 0) {
        shutdown(server->listen_fd, SHUT_RDWR);
    }

    pthread_join(server->thread, NULL);

    server->started = false;

    return 0;
}
