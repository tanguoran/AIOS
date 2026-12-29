# 17　一个小球、两个串口和一轮推理

## 从手指出发

v0.0.5 的入口留在下沿。收起时是 8 × 8 VU 的命中区。球面与星光使用显示层的连续几何。点球或按 `/` 后，输入条的宽度按字形 advance 累加，从 30 VU 逐步扩展到 76 VU，超过后只滚动内部文字。Enter 或箭头提交，Esc 取消，点击外部放弃未提交草稿。回答只显示一行摘要，主动点击才展开，每页最多 9 行。问答面板不改变任何业务对象。

```text
USB tablet / keyboard → evdev → Display::next → Session::keyboard / dispatch
                                                    ↓
ttyAMA0 → aios-shell → SOCK_SEQPACKET → Questions::pollOne → Conversation::command
                                                                ↓
                                              pthread_create → HTTPS → SSE
主线程 100 ms 内轮询 → tick → 文本增量 / 完整工具请求 → 本地校验 → 更新场景
           ↓                         ↓                         ↓
    串口分包回复                  小球摘要                   DRM → UTM
```

[Display](../../src/display.cpp) 和 [Session](../../src/protocol_main.cpp) 负责输入和焦点。[UI](../../src/protocol_ui.cpp) 每帧根据当前状态产生一组临时命中区域。用户按下、抬起必须仍命中同一操作。输入时优先消费字符，避免 `c` 被解释为清屏，`a` 被解释为切换闹钟。当前直接映射美式键位的小写字母、数字、空格及有限标点。UTF-8 中文可从第一串口提交，图形键盘尚无输入法。构建时按项目标签和 GB2312 常用汉字集生成字形覆盖图，未包括的符号显示为问号，串口仍可显示原字符。

### 为什么 QEMU 有键盘，第一次 UTM 却不能打字

首轮 UTM 依次注册 tablet、mouse、keyboard。旧启动逻辑等到 `event1` 就降权，两台指针设备满足条件，键盘在此后出现。进程以 UID 1000 再打开 `event2` 得到 `EACCES`。QEMU 原本只配置 tablet 和 keyboard，无法发现这个问题。

修复后，`Display::open` 对已打开的节点调用 `ioctl(EVIOCGBIT(EV_KEY, ...))`，同时检查 `KEY_A + KEY_ENTER` 及 `BTN_LEFT` 或 `BTN_TOUCH`。最多等 4 秒，超时仍允许来宾进入可用模式。打开设备后清空附加组、设置 GID 和 UID 为 1000。描述符继续可用，未给所有进程开放设备。这个处理覆盖冷启动枚举。降权之后新增的设备仍需由未来的设备服务授权。

在 Linux 6.18.7 的 `drivers/input/evdev.c`，从 `evdev_ioctl_handler`、`handle_eviocgbit` 追到设备的能力位图。实际输入则经 `poll(2)` 和 `evdev_read` 到达用户空间。用 `make test-cloud` 复现三台设备，查看 `build/logs/cloud-serial.log` 中的 `canvas: event` 行。设备顺序没有协议保证。

## 两条串口各负责什么

日常入口见[固定 AIOS 与一键启动](32-daily-aios.md)。双击根目录的 [ai.command](../../ai.command) 自动启动日常机，复用原有的第二串口协议。以下 Cloud 实验保留以前的专用命令。

2026-12-21，在 Mac 上从项目目录以外执行脚本。无运行来宾时给出启动提示。启动 AIOS Orbit Media A 后只读握手通过。用临时 0600 文件中的随机测试值运行同一入口，从第一串口读到 `cloud=on key=loaded`。执行 `ai off` 后回到 `cloud=off key=missing`，再正常关机。该测试只验证凭据通道及来宾状态，没有请求模型。宿主回归运行 `python3 -B tools/test-ai-start.py`。

| 设备 | 数据和所有者 | 安全边界 |
| --- | --- | --- |
| `ttyAMA0` | BusyBox init 的控制台。Shell 读取命令。普通问题和答复可见 | `ai key` 仅在真实终端临时取消 ECHO、ECHONL 和 ISIG，最多等待 60 秒，恢复 termios 后再发送。不要在普通提示符粘贴凭据 |
| `ttyAMA1` | UTM 独立伪终端。图形进程降权前以 `O_NOCTTY + O_NONBLOCK` 打开，设为 raw，进入事件循环后读取 | 只处理握手和一次密钥加载，不解释业务命令，不回显。仅在默认地址、默认模型、无已有凭据且空闲时才可加载并启用 |

在 Mac 运行 `python3 -B tools/utm-connect.py --check` 不读取密钥。运行 `make connect` 时，[Cloud 与 Canvas 连接器](../../tools/utm-connect.py)校验 UTM 名称、UUID、包路径、启动文件和校验清单，查询运行中实例的第二串口。检查字符设备属主后用 `O_NOFOLLOW` 打开并复查身份。握手成功后，[凭据读取器](../../tools/credentials.py) 从私有普通文件或 macOS 文本剪辑提取单行值。地址只由本机配置决定，不经模型选择。

[KeyPort](../../src/key_port.hpp) 在来宾中接收 HELLO 后开放 5 秒窗口，拒绝超长或非法帧，返回固定状态，并清理临时缓冲。串口与本地文件权限建立在可信开发主机和可信镜像的前提下。握手只用于避免发错设备，不具备密码学远程证明或抵御同宿主恶意进程的能力。不要保存含密钥的 VM 内存快照。`ai off` 撤销后清除应用持有的凭据，无法清除用户选定的宿主原文件、已发送请求或外部服务的记录。

串口输入可跟踪 `drivers/tty/serial/amba-pl011.c` 的 `pl011_int → pl011_rx_chars`，再到 `drivers/tty/n_tty.c` 的 `n_tty_receive_buf2` 和 `n_tty_read`。raw 模式下应用自己处理分帧，不能假定一次 `read` 就是一条完整消息。串口 0 的隐藏输入则保留规范行处理。调试只使用随机测试凭据，避免跟踪含真实内容的读写缓冲。

## 谁拥有线程和连接

[Shell](../../src/shell.cpp) 连接 [Questions](../../src/canvas_questions.hpp)，验证 root 创建的监听端。接收端检查对端 UID、进程句柄和 Core 的私有 `session.check_shell`。底层为 `AF_UNIX/SOCK_SEQPACKET`。Linux 6.18.7 的 `net/unix/af_unix.c` 中 `unix_seqpacket_sendmsg` 和 `unix_seqpacket_recvmsg` 保留消息边界。串口命令、隐藏输入、普通问题三类帧分别使用 `@`、`!` 和 `?` 前缀。

- [Conversation](../../src/conversation.cpp) 接管异步请求的已连接描述符。`+` 包表示已开始或追加文字，每包最多 1024 字节，按 UTF-8 边界切分。最后一包给出固定结果。慢客户端、挂断或取消会终止后续操作。
- 工作线程只借用配置和当轮请求，通过互斥量和原子完成标记交付增量与结果。主线程在 `pthread_join` 后使用完整的工具参数。关闭云端时先撤销授权再等待线程退出，避免另一个线程仍在读密钥时改写它。单个 HTTP 请求默认 180 秒，整轮限制 600 秒。新版按[期限和重复批次](22-tool-chain.md)控制继续推理，取消累计请求与工具调用次数上限。每轮可显示的回答缓存上限 256 KiB。取消只阻止后续执行，不撤销已提交操作。
- 成功的普通问答按[会话容量](../context-engine.md#会话历史)保留，不按轮数或空闲时间淘汰。结构化输出必须是合法 JSON 对象。使用一次状态授权产生的工具结果不写回普通聊天历史。长期偏好与跨任务历史仍按[上下文设计](../context-broker.md)单独推进。

## 复现实验

1. `make test-cloud` 先点击小球，输入并取消，比较收起前后的像素，再检查模型工具、最近问答回传、忘记、一次授权、断流、超时、取消和中途关闭。测试证书仅追加到临时 initramfs。模拟服务按收到的字段断言历史范围，不持久化请求。
2. `make test-online` 使用正式镜像和系统 CA 做无密钥探测。`make test-live` 通过私有第二串口启用真实凭据并提交显示时间与比较 Linux IPC 两个问题，可能计费。后者只检查工具回执并保留画布截图，不保存串口正文。
3. UTM 启动 **AIOS Cloud**，先确认三个输入设备与 `net=ready`。执行 `make connect`，按 `/` 输入 `show me the time`，然后提交 `compare linux pipes and shared memory`。观察时钟和比较卡是否同时存在，点击选项切换正文。实验完成后可在串口 `ai off`，必要时 `poweroff`。参见[主动绘制与本地切换](18-proactive-canvas.md)。
