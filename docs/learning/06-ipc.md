# 06 从串口 Shell 到 Core 的本地 IPC

v0.0.2 将 v0.0.1 的同进程调用拆成两个进程。先在虚拟机运行 `status`。观察 Shell 的 PID、回复中的 Core PID 和 `uid=1000`。这三个数字分别来自 Shell 的 `getpid()`、Core 的 `getpid()` 和内核保存的对端凭据。

v0.0.4 沿用 Phase 2 的 `/run/aios.sock` 字节流协议，并在这条通路上增加[工作日闹钟](12-clock-core.md)的受限读写。`ask` 则直接连接[协议工作台](13-protocol-workbench.md)的 `/run/aios-questions.sock`，使用 `SOCK_SEQPACKET` 保留消息边界。下文的请求号、LF 分帧和订阅规则仅适用于 Core。

## 跟踪一次写入

在新连接上依次输入 `watch`、`put note 你好 白板`、`get note`。假设请求号从 1 开始且对象此前不存在，预期协议交互如下。箭头用于区分方向，实际字节流按 LF 分行。

```text
Shell → Core   1 event.subscribe
Core  → Shell  OK 1
Shell → Core   2 object.put note 你好 白板
Core  → Shell  EVENT 2 object.changed note 1
Core  → Shell  OK 2 note 1
Shell → Core   3 object.get note
Core  → Shell  OK 3 note 1 你好 白板
```

1. [Shell](../../src/shell.cpp) 将命令翻译成能力名和参数，分配请求号。发起请求时仍会处理穿插的事件，只有匹配请求号的 OK 或 ERR 能完成本次调用。
2. [Server](../../src/server.cpp) 的 `receive` 把字节拼成一行。[Core](../../src/core.cpp) 的 `dispatch` 在注册表中查找能力、检查访问权限、校验参数，将连接的 UID 传给 [Store](../../src/store.cpp)。
3. `object.put` 提交成功后，Core 同时产生事件与回复。Server 把事件排入所有同 UID 订阅连接的发送队列，再把回复排入写入方的队列。写入方若已订阅，会先收到事件。写入失败时只回复错误。
4. 事件包含源请求号、键和新修订号。请求号由调用者分配，不同连接可能使用相同数字。订阅者应按 UID 范围内的键和修订号识别变化，按需取回最新值。订阅跟随连接，重复订阅不会叠加，退订或断开会取消后续通知。重连需要重新订阅，断线期间的事件不会重放。

请求号范围为 1 至 2147483647。每条请求上限为 512 **字节**，不含 LF。能力名和键使用 ASCII，值为 1 至 256 字节的 UTF-8 文本，允许空格。[文本验证](../../src/text.hpp) 在完整帧上完成，避免误拒被分割到两次读取中的多字节字符。非法编码、控制字符和超长帧都会触发 `ERR 0 invalid`，该行丢弃后仍能解析下一行。合法请求的错误携带原请求号。回复与请求的上限不同，列出 64 个最长键时，回复可能超过 2 KiB。

## 身份与权限

来宾的 [inittab](../../board/virt/overlay/etc/inittab) 分别拉起 root Core 和 Shell。Shell 在连接前调用 `setgroups`、`setgid`、`setuid` 下降到 UID/GID 1000。Core 的监听节点 `/run/aios.sock` 属于 root 和组 1000，权限为 0660。Linux 在连接时记录对端凭据，Server 对已接受的连接查询 `SO_PEERCRED`。macOS 使用 `getpeereid`。协议没有允许请求者指定身份的字段。

| 能力 | 来宾 UID 1000 | 来宾 UID 0 | 宿主启动者 |
| --- | --- | --- | --- |
| `system.status`、`capability.list` | 允许 | 允许 | 允许 |
| `event.subscribe`、`event.unsubscribe` | 本 UID | 本 UID | 本 UID |
| `object.put`、`object.get`、`object.list` | 本 UID | 本 UID | 本 UID |
| `admin.stats` | 拒绝 | 允许 | 拒绝 |
| `system.reboot`、`system.poweroff` | 允许 | 允许 | 拒绝 |
| `clock.alarm.get`、`clock.alarm.set` | 仅受信 Runtime | 拒绝 | 仅限同 UID 测试 |

其他 UID 没有调用权限。普通 Shell 的 `caps` 仍列出原有十项，包含受限的 `admin.stats`。来宾 Core 只向通过身份检查的 Runtime 额外列出两项闹钟能力，每次调用都重新检查访问策略。宿主模式的节点权限为 0600，允许启动者直接在测试目录验证闹钟读写，即使以 root 运行也不授予管理和电源权限。

来宾模式还会检查 Core 自身是 BusyBox PID 1 的直接 root 子进程。电源命令先把成功回复全部送入内核缓冲区，再向 init 发送信号。回复表示请求已被接受，最终结果仍需从整机重启或退出确认。

通用对象依旧按 UID 隔离。对闹钟，Server 在接受连接时还核对 `/proc/<pid>/exe` 与 `/usr/bin/aios-protocol` 的文件身份，并用 `SO_PEERPIDFD` 检查原进程存活。用户确认由 Runtime 负责。连接一旦建立，转交描述符会保留原连接身份，因此当前设计不传递描述符。

## Linux 6.18.7 中的数据流

| 观察点 | 内核源码与阅读入口 |
| --- | --- |
| 建立本地连接 | `net/socket.c` 中的 `socket`、`bind`、`listen`、`connect`、`accept`。转入 `net/unix/af_unix.c` 的 `unix_bind`、`unix_stream_connect`、`unix_accept`。启用 `CONFIG_NET` 和 `CONFIG_UNIX` 即可使用本地套接字，数据无需经过网卡 |
| 对端身份 | `net/unix/af_unix.c` 的 `prepare_peercred`、`init_peercred`。随后 `getsockopt` 进入 `net/core/sock.c` 的 `SO_PEERCRED` 分支，从已保存凭据构造 `ucred` |
| 发送与唤醒 | `unix_stream_sendmsg` 为普通发送分配 `sk_buff`，用 `skb_copy_datagram_from_iter` 复制数据，加入对端 `sk_receive_queue`，再通过 `sk_data_ready` 唤醒等待者 |
| 等待与接收 | `fs/select.c` 的 `do_poll`、`net/unix/af_unix.c` 的 `unix_poll` 判断就绪。接收路径经过 `unix_stream_recvmsg` 和 `unix_stream_read_generic`。跟踪 ARM64 的 libc 封装时也要注意 `ppoll`、`sendto`、`recvfrom` 等实际系统调用 |

`SOCK_STREAM` 只保证同一连接上的字节顺序。单次发送可能只写入一部分，单次接收可能返回半条请求或多条请求。Server 以非阻塞方式轮询最多 16 个连接，每轮每个可读连接取至多 128 字节。存在积压时优先等待该连接可写，短写后保留未发送尾部，遇到 `EAGAIN` 则等待下一次就绪。忽略 `SIGPIPE` 可让单个断开的客户端只影响自己的会话。

每连接待发队列上限 32 KiB。慢订阅者积压过多会被断开，避免无限占用内存。批量发请求的客户端应同时读取回复，否则双向缓冲区都满时可能互相等待。事件循环串行执行对象操作，磁盘同步仍可能推迟其他请求。后续优先测量存储延迟，再决定是否引入工作队列。

## 验证与排障

- 在项目根执行 `make test-host`，重点阅读 [协议测试](../../src/test_ipc.py)。用两个独立连接验证事件分发、重复订阅、关闭连接后订阅数恢复和进程被杀后的重连。宿主测试使用临时目录，不执行来宾电源操作。
- 在来宾执行 `caps` 和 `admin`，前者应包含 `admin.stats`，后者应返回 `denied`。输入 `watch` 再执行 `status` 应显示 `subscribers=1`，执行 `unwatch` 后再查询应为 0。
- 若收到 `storage=unavailable`，先看挂载日志。[入口](../../src/main.cpp) 会比较根目录和 `/data` 的设备号，挂载失败时禁用对象服务，避免无意中把持久数据写入 initramfs。
- 若串口仍响应 `version` 却无法执行 `status`，先检查 Core 是否启动、`/run` 是否可写、两侧 UID/GID 和节点权限是否匹配。用 `make debug` 加载同版本 `vmlinux` 后，可在 LLDB 依次设置 `breakpoint set --name unix_stream_connect` 和 `breakpoint set --name unix_stream_sendmsg`。首次请求前观察连接建立，再用 `bt` 查看对应系统调用栈。调试暂停可能导致调用超时，写入超时后先读回对象再决定是否重试。
