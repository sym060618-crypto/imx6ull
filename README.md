# industrial_terminal

IMX6ULL 工业设备监控与控制终端示例项目。

该程序用 C 语言实现一个简化的工业终端，支持通过 TCP 和 UART 接收控制命令，统一解析协议后驱动状态机，并周期性输出设备状态文件和运行日志。

## 功能概览

- TCP 服务端接收控制命令
- UART 串口接收控制命令
- 统一协议解析模块
- 线程安全状态机
- 设备状态模拟输出
- 配置文件加载
- 运行日志记录

系统状态包括：

- `IDLE`
- `RUNNING`
- `ALARM`
- `FAULT`

支持的典型命令：

- `start` / `RUN`：进入运行状态
- `stop`：停止运行
- `reset` / `RESET`：复位到空闲状态
- `fault` / `FAULT`：进入故障状态
- `status`：查询当前状态
- `TEMP:<value>`：上报温度，超过阈值后进入告警状态

## 目录结构

```text
.
├── Makefile
├── config/
│   └── app.conf
├── include/
│   ├── common.h
│   ├── config.h
│   ├── device_ctrl.h
│   ├── log.h
│   ├── net_server.h
│   ├── protocol.h
│   ├── state_machine.h
│   └── uart.h
├── scripts/
│   ├── test_tcp.sh
│   └── test_uart.sh
└── src/
    ├── config.c
    ├── device_ctrl.c
    ├── log.c
    ├── main.c
    ├── net_server.c
    ├── protocol.c
    ├── state_machine.c
    └── uart.c
```

`build/` 和 `log/` 是本地构建、运行产物，已通过 `.gitignore` 排除。

## 编译

依赖：

- `gcc`
- `make`
- `pthread`

编译：

```bash
make
```

生成程序：

```text
build/industrial_terminal
```

清理：

```bash
make clean
```

## 运行

```bash
make run
```

或：

```bash
./build/industrial_terminal
```

默认读取配置文件：

```text
config/app.conf
```

默认 TCP 端口为 `9090`，设备状态输出到：

```text
log/device_status.txt
```

运行日志输出到：

```text
log/runtime.log
```

## 配置说明

`config/app.conf` 示例：

```ini
server_port=9090
enable_uart=1
uart_dev=/tmp/ttyIMX6ULL
uart_baudrate=115200
temp_alarm_threshold=50
device_status_path=./log/device_status.txt
log_file=./log/runtime.log
```

主要配置项：

- `server_port`：TCP 服务监听端口
- `enable_uart`：是否启用 UART，`1` 启用，`0` 禁用
- `uart_dev`：UART 设备路径
- `uart_baudrate`：UART 波特率
- `temp_alarm_threshold`：温度告警阈值
- `device_status_path`：设备状态输出文件
- `log_file`：运行日志文件

## TCP 测试

先启动程序：

```bash
make run
```

另开终端执行：

```bash
./scripts/test_tcp.sh
```

也可以手动发送命令：

```bash
echo status | nc 127.0.0.1 9090
echo start | nc 127.0.0.1 9090
echo TEMP:60 | nc 127.0.0.1 9090
echo reset | nc 127.0.0.1 9090
```

## UART 测试

Ubuntu 本地测试可用 `socat` 创建一对虚拟串口：

```bash
socat -d -d pty,raw,echo=0,link=/tmp/ttyIMX6ULL pty,raw,echo=0,link=/tmp/ttyTEST
```

保持 `socat` 运行，再启动程序：

```bash
make run
```

另开终端执行：

```bash
./scripts/test_uart.sh
```

## 模块说明

- `main.c`：程序入口，负责模块初始化、启动和退出清理
- `config.c`：加载配置文件
- `net_server.c`：TCP 服务端线程
- `uart.c`：UART 读取线程
- `protocol.c`：命令协议解析
- `state_machine.c`：系统状态机
- `device_ctrl.c`：设备状态模拟输出
- `log.c`：日志输出

## 目标平台

当前代码可在 Ubuntu 上编译测试，也可作为 IMX6ULL Linux 应用移植基础。交叉编译时可通过 `CC` 指定交叉编译器：

```bash
make CC=arm-linux-gnueabihf-gcc
```
