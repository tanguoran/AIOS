# 32 · 固定 AIOS 与一键启动

## 日常使用

首次使用或从旧版迁移，请先按[个人密钥配置](../../README.zh-CN.md#在-apple-silicon-mac-上启动)把自己的密钥放在 `~/.config/aios/deepseek.key`，权限为 `0600`。`AIOS_KEY_FILE` 可以指定仓库外的另一个个人文件。启动器不再尝试项目目录中的旧剪辑或密钥文件。

双击根目录的 [ai.command](../../ai.command)。终端等价命令为 `./ai.command`。窗口名为 **AIOS**，等右上角显示「网络已连接」「云端开启」后再提问。已经在运行时再次双击不会重启来宾。已经开启时脚本不重新装载密钥。关机仍会清除本次临时布局和会话。

日常机沿用原 Media A 的 `out/AIOS-OrbitMediaA.utm` 和双串口，配置为 WA、外置控件、输出专用 HDA。只有这台来宾参与启动。早期 `out/AIOS.utm` 仍是串口版，不能按显示名寻找目标。旧版本从 UTM 资源库移除了快捷方式，包和数据盘仍在 `out/`。需要特定历史实验时可以单独打开对应包。

## 从双击到来宾就绪

1. [脚本](../../tools/ai_start.py) 由仓库目录运行。对启动器文件使用非阻塞 `flock`，从选择目标到验证结果都保持锁。另一次并发调用直接退出。脚本退出时操作系统释放锁。
2. [Guest.checked](../../tools/utm-orbit.py) 检查本项目包的 UUID、名称、QEMU 启动参数、共享隔离、串口与磁盘，核对内核、initramfs 和只读 Web 卷的清单摘要。UTM 控制端再次比较 UUID、显示名和实际路径。未登记时只打开已核验的同一包。日常启动不重新打包，不创建新对象盘。
3. 仅从停止状态启动一次。正在启动就等待，运行中直接复用，遇到暂停、关机中或身份异常时停止。UTM 显示运行只代表虚拟机已启动。来宾还要经过 Linux、BusyBox init 和图形进程初始化。第二串口收到 `AIOS-READY` 才说明 [KeyPort](../../src/key_port.hpp) 已能处理握手。
4. [第一串口](../../tools/utm-canvas02.py) 只查询 `ai status`。收到明确的 `cloud=on key=loaded` 就复用会话。仅在确认关闭、无密钥且没有活动任务时才尝试开启。状态不明确、凭据清理中或正在操作面板时，不猜测状态，不强制关闭会话。
5. 需要开启时在第二串口重新握手，验证后才调用[凭据读取器](../../tools/credentials.py)。[Conversation::loadDefaultKey](../../src/conversation.cpp) 要求默认模型和端点、无现有密钥且空闲。收到 `AIOS-OK` 后由第一串口复查状态。连接准备阶段可重试无密钥握手，涉及密钥的写入不自动重放。启动器不发送模型请求。

主机端是 macOS 的 PTTY，使用 `open`、`fstat`、`tcsetattr`、`select`、`read`、`write`，退出时恢复终端属性。来宾的 `ttyAMA0` 和 `ttyAMA1` 由虚拟 PL011 提供。Linux 6.18.7 可从 `drivers/tty/serial/amba-pl011.c` 的 `pl011_int`、`pl011_rx_chars` 和 `drivers/tty/n_tty.c` 的 `n_tty_read` 排查。主机锁、UTM 配置和来宾串口是不同层面。串口职责见[记录 17](17-ai-shell.md)。

## 验证与故障定位

2026-12-21 在这台 Mac 上验证。原有 16 个 AIOS 包，15 个有对象盘。逐个核对停止状态与项目路径，使用 UTM 的「移除快捷方式」并确认界面明确说明保留数据。整理前后 16 个包仍存在，关机时 15 块对象盘的摘要一致。日常机只改显示名称，复用原 UUID 和对象盘。首次启动后未要求正在写入的 ext4 文件保持字节不变。

| 实验 | 观察 |
| --- | --- |
| 正常关机后 `make utm` | 更新目标仍是固定包，历史包不变 |
| 从项目外用临时随机测试值执行启动器 | 自动开机，来宾显示 `cloud=on key=loaded` |
| 换成无效凭据路径后再次启动 | 检测到已开启，没有再次读取密钥或重启 |
| 第一串口执行 `ai off` | 读回 `cloud=off key=missing` |
| 再次正常关机后在 Finder 双击 | 窗口标题为 AIOS，画布显示 deepseek-flash、网络已连接、云端开启。未发起推理 |

仅检查已运行来宾的密钥端口使用 `./ai.command --check`，不会开机或读取密钥。若正在暂停，先恢复。若显示镜像与当前构建不匹配，开发时应正常关机再执行 `make utm`。遇到包缺失或身份不符先核对原包路径，不要用同名历史机代替。

```sh
python3 -B tools/test-ai-start.py
python3 -B tools/test-orbit-packaging.py
python3 -B tools/test-utm-text.py
```

三组宿主测试分别通过 8、5、10 项。覆盖目标唯一、锁冲突、启动等待、无密钥诊断、模糊状态、失败不重发、重复连接与保留对象盘。
