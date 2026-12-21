# 08　Shell 如何同时接收键盘输入和对象事件

v0.0.2 把串口交互移到独立的 `aios-shell`。跟踪一次写入时，可以分别观察串口上的命令、Unix 套接字里的消息，以及下次读取对象时得到的版本号。入口见 [shell.cpp](../../src/shell.cpp)、[server.cpp](../../src/server.cpp) 和 [core.cpp](../../src/core.cpp)。

## 从一条命令开始

v0.0.4 保留了下面这条 Phase 2 命令路径。示例假设当前 Shell 刚启动、存储正常且尚无 `demo` 对象。已有对象再次写入时，版本号会递增。

```text
AIOS > watch
OK 1
AIOS > put demo Hello AIOS
EVENT 2 object.changed demo 1
OK 2 demo 1
AIOS > clear
AIOS > get demo
OK 3 demo 1 Hello AIOS
AIOS > unwatch
OK 4
AIOS > admin
ERR 5 denied
```

- `watch` 建立订阅。Core 收到的请求是 `1 event.subscribe` 加换行符。
- `put` 生成 `2 object.put demo Hello AIOS`。Core 确认写入后，把事件交给同一 UID 下已订阅的连接，再给写入方应答。自己也在订阅时，一次调用就能观察到两行输出。
- `EVENT 2` 与 `OK 2` 中的 2 都来自写入请求。末尾的 1 是对象版本。不同 Shell 可以独立使用相同编号，事件编号不能充当全局唯一 ID。客户端只用当前连接上编号匹配的 `OK` 或 `ERR` 结束等待。
- `clear` 仅向本地终端写清屏转义序列。它不会向 Core 发请求，也不会改动订阅或对象。再用 `get` 可以重建展示内容。
- `caps` 在普通 Shell 中列出十个 Core 能力。即使能看到 `admin.stats`，普通用户调用 `admin` 仍会收到 `denied`。[工作日闹钟](12-clock-core.md)的读写能力只向受信 Runtime 列出，修改闹钟也不会触发 `watch` 的通用对象事件。

## v0.0.4 的本地提问

在 `aios.canvas=protocol` 来宾中，可在上例的 `watch` 与 `put` 之间输入 `ask 东京现在几点`。Shell 直接向[协议工作台](13-protocol-workbench.md)提问，下一条 `put` 仍用请求号 2。`ask` 不经 Core，不调用模型，也不能代替闹钟确认。

[提问通道](../../src/canvas_questions.hpp)在 `/run/aios-questions.sock` 使用 `SOCK_SEQPACKET`，每次连接只收发一问一答。问题和答复均为单行 UTF-8 文本，分别限 256 和 1024 字节。Shell 核验监听时记录的 root 凭据，工作台降权后只接收 UID 1000 的连接。Shell 等待答复最多 2 秒，期间暂停读取 Core 事件，返回后继续处理原订阅。宿主 Shell 不连接来宾提问通道。宿主模式或工作台未监听时，有效提问会得到 `Canvas questions unavailable.`。

## 进程与身份

[BusyBox inittab](../../board/virt/overlay/etc/inittab) 分别拉起 Core 和 Shell。来宾中的 Shell 会依次执行 `setgroups(0, nullptr)`、`setgid(1000)`、`setuid(1000)`，清空附加组后再放弃特权。任一步失败，进程就退出。Shell 第一次调用 Core 能力时才连接 `/run/aios.sock`。Core 在 Linux 上通过 `SO_PEERCRED` 取得对端身份。

执行 `status`。本地 `uname()` 和 `getpid()` 提供内核、架构和 Shell PID。返回帧中的 `pid` 是 Core PID，`uid` 是 Core 观察到的客户端 UID，来宾中应为 1000。`subscribers` 只统计同一 UID 下的订阅连接。`storage=unavailable` 表示对象存储不可用，进程仍可能正常响应。

在空行按 Ctrl+D，规范模式下 `read` 返回 0，Shell 退出。PID 1 会重新拉起 Shell。再次运行 `status`，比较两个 PID，并确认旧连接的订阅被释放。若要继续接收通知，需要重新 `watch`。

`reboot` 和 `poweroff` 均由 Core 授权后请求 PID 1 执行。Shell 在等候该应答时临时阻塞 SIGTERM 和 SIGHUP，刷新串口输出后恢复原来的信号掩码。收到成功应答后，Shell 关闭连接，暂停处理命令，也不会再次显示提示符。若 6 秒后仍未被 init 终止，Shell 会提示超时并恢复交互。

## Core 连接的等待、分帧与失败处理

1. `Shell::run` 用 `poll` 同时等待标准输入与 Core 连接。未连接时套接字槽位为 -1。空闲时，即使串口上没有回车，已订阅的 Shell 也能展示其他客户端产生的事件并重印提示符。
2. `read` 返回的字节按换行分隔。命令缓冲上限为 293 字节，足以容纳 `put `、32 字节键、一个空格和 256 字节值。超长行会被丢弃到下一次换行，避免执行截断的前缀。命令两端空白会被去掉，值内部可有空格，UTF-8 中文字符按编码字节计数。
3. `SOCK_STREAM` 提供有序字节流。一次 `recv` 可能只收到半个 UTF-8 字符，也可能同时收到事件与应答。`Shell::receive` 跨读取保留尚未结束的帧，`Shell::handle` 在换行后调用 [valid_text](../../src/text.hpp) 校验整帧，再向终端输出。请求上限为 512 字节。`list` 最多返回 64 个键，客户端单独为这个更大的响应预留空间。
4. 每个连接一次只等待一条请求。`connect_core` 为服务启动竞争预留约 2 秒。建立连接后，发送和接收共用一个 2 秒的单调时钟截止时间。中途到达的事件不会延长这段时间。SIGPIPE 被忽略，客户端通过写入返回值处理断连。
5. 收不到匹配应答时，Shell 关闭连接。写入可能已经提交，应先用 `get` 确认再决定是否重试。下次 IPC 命令可以重新连接，旧订阅随连接消失。当前事件总线仅投递实时通知，断连期间的变化需要重新查询对象状态。

## Linux 6.18.7 源码入口

| 观察点 | 入口及跟踪方向 |
| --- | --- |
| 降权 | `kernel/groups.c` 的 `setgroups`，`kernel/sys.c` 的 `__sys_setgid`、`__sys_setuid` |
| 等待两个文件描述符 | `fs/select.c` 的 `ppoll` → `do_sys_poll` → `do_poll` → `do_pollfd`。留意 libc 的 `poll()` 与 ARM64 实际系统调用名可能不同 |
| 串口读就绪 | `drivers/tty/n_tty.c` 的 `n_tty_poll` 和 `n_tty_read`。换行、EOF 与回显由行规程处理 |
| 连接、收发和就绪 | `net/socket.c` 的 `__sys_connect`、`__sys_sendto`、`__sys_recvfrom`、`sock_poll`。在 `net/unix/af_unix.c` 中对应 `unix_stream_connect`、`unix_stream_sendmsg`、`unix_stream_recvmsg` 和 `unix_poll` |
| 等待者被唤醒 | 在 `fs/select.c` 的 `pollwake` 观察等待队列回调，再单步查看 `do_poll` 重新检查的就绪位 |

## 双客户端实验

先运行 `make test-host`。在 Mac 的第一个终端，从项目根目录启动测试 Core，打印的临时目录留给另外两个终端。

```sh
d=$(mktemp -d /private/tmp/aios-demo.XXXXXXXX)
printf '%s\n' "$d"
out/host/aios-core --host "$d/core.sock" "$d/objects"
```

另外两个终端也进入项目根目录，将下面的目录替换为实际打印的路径，分别运行一次。

```sh
out/host/aios-shell --host /private/tmp/aios-demo.XXXXXXXX/core.sock
```

在第二个终端输入 `watch`，等应答后保持空闲。在第三个终端输入 `put demo hello`，观察第二个终端是否立即出现 `EVENT`。在第二个终端执行 `unwatch` 后重复写入。最后对两个 Shell 按 Ctrl+D，在 Core 终端按 Ctrl+C。宿主测试使用当前用户权限和临时目录，不访问来宾数据盘。

[自动测试](../../src/test_shell.py) 还覆盖了 Core 重新启动、静默连接超时及禁止自动重发写入。若要跟踪进程内部的数据流，可用 `make -C src all OUT="$PWD/out/host-debug" CXXFLAGS="-O0 -g"` 编译宿主调试版，再用 LLDB 在 `aios::Shell::receive` 和 `aios::Shell::handle` 设断点，分别比较单次读取长度与完整帧内容。
