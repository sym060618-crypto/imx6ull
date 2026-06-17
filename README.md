# industrial_terminal

IMX6ULL 工业设备监控与控制终端项目。

该程序用 C 语言实现一个工业终端应用，支持通过 TCP、UART 和本地 Linux input 按键接收控制命令。所有输入统一交给协议解析模块转换为状态机事件，再驱动设备控制线程输出三色 LED、PWM 呼吸灯/蜂鸣器状态，并周期性写入设备状态文件和运行日志。

## 功能概览

- TCP 服务端接收控制命令
- UART 串口接收控制命令
- Linux input 本地按键接收控制命令
- 统一协议解析模块
- 线程安全状态机
- 三色 LED sysfs 控制
- PWM 呼吸灯/蜂鸣器控制
- 设备状态文件输出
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

本地按键默认读取 `/dev/input/event1`，当前按键映射为：

- `KEY_ENTER`：START
- `KEY_ESC`：STOP
- `KEY_F`：FAULT
- `KEY_R`：RESET

如果目标板没有对应 input 设备，程序会打印警告并继续运行 TCP、UART 和设备控制模块。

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
│   ├── key_input.h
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
    ├── key_input.c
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

程序启动后会尝试打开本地按键设备：

```text
/dev/input/event1
```

该设备不存在时不会影响 TCP 和 UART 测试。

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

## 本地按键

本地按键模块读取 Linux input 事件，并把按键转换为协议命令后复用 `protocol.c`：

```text
input_event -> key_input.c -> protocol_parse() -> state_machine_handle_event()
```

默认设备路径在 `main.c` 中为：

```text
/dev/input/event1
```

目标板设备树或按键驱动建议映射：

```text
KEY_ENTER -> START
KEY_ESC   -> STOP
KEY_F     -> FAULT
KEY_R     -> RESET
```

## 硬件输出

设备控制线程会根据状态机状态输出三色 LED 和 PWM：

- `IDLE`：三色 LED 关闭，继电器关闭，PWM 关闭
- `RUNNING`：绿灯亮，继电器打开，PWM 关闭
- `ALARM`：黄灯 1 秒闪烁，继电器保持打开，PWM 关闭
- `FAULT`：红灯亮，继电器关闭，PWM 呼吸输出

当前代码使用的 sysfs 路径：

```text
/sys/class/leds/green-led/brightness
/sys/class/leds/yellow-led/brightness
/sys/class/leds/red-led/brightness
/sys/class/pwm/pwmchip0/pwm0
```

PWM 参数：

```text
period = 1000000 ns
step   = 50000 ns
tick   = 50000 us
```

当前 PWM 接法按低电平有效处理：`duty_cycle` 越小，LED/蜂鸣器越亮或越强；`duty_cycle = period` 时关闭。

## 模块说明

- `main.c`：程序入口，负责模块初始化、启动和退出清理
- `config.c`：加载配置文件
- `net_server.c`：TCP 服务端线程
- `uart.c`：UART 读取线程
- `key_input.c`：Linux input 按键读取线程
- `protocol.c`：命令协议解析
- `state_machine.c`：系统状态机
- `device_ctrl.c`：设备状态输出、三色 LED 和 PWM 控制
- `log.c`：日志输出

## 目标平台

当前代码可在 Ubuntu 上编译测试，也可作为 IMX6ULL Linux 应用移植基础。交叉编译时可通过 `CC` 指定交叉编译器：

```bash
make CC=arm-linux-gnueabihf-gcc
```
