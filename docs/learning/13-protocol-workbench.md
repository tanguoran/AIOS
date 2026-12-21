# 13　从串口提问到图表上的一次指向

**实验目标**　跟踪一句“为什么新版预览变慢”，弄清文字、图形和持久数据分别由谁更新。运行环境为 v0.0.4、ARM64 Linux 6.18.7、UTM 或 QEMU。图形端使用本地关键词规则和固定样例，没有模型推理、相机采集或网络上传。

前置阅读可从[显示与输入](10-living-canvas.md) · [协议事务](11-canvas-protocol.md) · [闹钟提交](12-clock-core.md)开始。想直接编辑协议请求可使用[宿主 JSON 实验](protocol-cli.md)，该进程有自己的场景。

## 1　先让两条输入路径相遇

[启动脚本](../../board/virt/overlay/etc/aios-display) 读到 `aios.canvas=protocol` 时运行 `aios-protocol`。在 UTM 的 **AIOS Canvas Protocol** 中打开图形显示和这台机器的串口。单独运行 `make run` 只有串口，两个虚拟机也不共享 `/run`。

```text
ttyAMA0 → aios-shell → /run/aios-questions.sock → Questions::pollOne
                                                   ↓
                                          Workbench::ask
                                                   ↓
           Session::keyboard ──────────→ 本地选择 / 组合节点 / 预览
evdev ──┤                                          ↓
           UI::hit → Session::dispatch → Runtime::apply → inspect
                                                   ↓
                                    UI::draw → Display::present → fb0

用户确认 → Session::confirm → /run/aios.sock → Core → alarms/weekday
```

工作台启动时先展示两个样例，便于观察。要验证按需出现，先在画布上解除固定，再按 `R`、`T` 隐藏时钟，然后在串口逐行输入。

| 输入或操作 | 预期与观察点 |
| --- | --- |
| `ask 东京现在几点` | 串口返回 JST 时间，隐藏的时钟保持隐藏 |
| `ask 右上角放一个时钟` | 显式创建时钟。重复请求复用已有卡片 |
| `ask 只讲不画`、`ask 为何新版预览变慢` | 未固定的分析和推演收起。回答以 `Text.` 开头，仍有数值结论 |
| `ask 恢复图解` | 显式恢复图表。默认选中 `display_wait` |
| 点绿色处理段或按 `2`，再输入 `ask 展开这里` | 回答含 `Detail process`。在原窗口展开，并保留处理段的选中状态 |
| `ask 如果等待只有 6 ms` | 串口报告 25 ms。拖动滑块后只有假设行和推演数值更新，仍能核对原始样例 |
| `ask 收起`、`ask preview latency` | 收起后无自动重画。显式 `ask show chart` 才恢复 |

规则只识别有限短语，输入的“这里”由最近选中阶段解释。时钟位置来自卡片构造器，无法从任意方位词生成布局。已关闭的窗口和“仅文字”是两个独立状态。关闭「仅文字」不会抹掉之前的关闭记录。按 `R` 可以重置未固定工作区。

## 2　为什么 Shell 看到 root，界面却以 UID 1000 运行

[Questions](../../src/canvas_questions.hpp) 在降权前用 `socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)` 建立监听，依次 `bind`、`chown`、`chmod`、`listen`。路径属于 root:1000，权限 0660，已有路径不会被替换。打开设备后清除附加组，切换 GID 和 UID 至 1000。[Shell](../../src/shell.cpp) 在 `connect` 成功后用 `getsockopt(SO_PEERCRED)` 检查监听时保存的 UID 0。服务端在 `accept4` 后检查发起连接的 UID 1000。

一次连接只处理一问一答。`SOCK_SEQPACKET` 保留消息边界，单次 `send` 对应一包。接收缓冲区比上限多一字节，超过 256 字节的问题或 1024 字节的回答会被拒绝，避免把截断文本当成有效指令。身份检查限定本地通道的使用者，问题文本没有 Core 操作权限。

- [事件循环](../../src/protocol_main.cpp) 优先读输入。空闲时每次最多处理一个问题。连接已到、首包未到时，非阻塞 `poll` 允许下一轮再收，服务端用 `CLOCK_MONOTONIC` 限制等待为 250 ms。检测到挂断时丢弃请求。弹窗或拖动中收到问题会答 `Busy`。
- Shell 最长等待 2 秒。断开和处理可能竞态，超时无法证明画面没有改变。检查当前界面后再提问。需要写闹钟时，必须走另一条通道与可信确认流程。
- 对照 Linux 6.18.7 的 `net/socket.c` 中 `__sys_connect`、`__sys_accept4`，再读 `net/unix/af_unix.c` 中 `unix_seqpacket_ops`、`unix_listen`、`unix_stream_connect`、`unix_accept`。跟踪 `copy_peercred` 和 `init_peercred`，到 `net/core/sock.c` 查 `SO_PEERCRED`。沿 `unix_seqpacket_sendmsg` 与 `unix_seqpacket_recvmsg` 看消息如何复用数据报队列。

## 3　区分结构、绑定值和证据

[Workbench](../../src/protocol_scenes.cpp) 每次开始新问题时推进轮次。涉及结构的操作携带当前场景修订、视口版本、请求号和轮次，经 `submit → apply → inspect` 更新快照。`expand` 同批改按钮、图表高度、详情位置及证据行。若任何一项无效，旧布局仍可用。

时钟卡片是 `column` 中的两段文字和一行开关与按钮。36 × 20 VU，在 8 px/VU 下为 288 × 160 像素。来宾时间按 UTC+9 换算，跨分钟更新 `time.jst`。闹钟绑定由 Core 提供，只有确认后才尝试保存并读回。提醒在工作日目标分钟、图形程序运行且没有其他弹层或按住操作时弹出。本次进程内同一分钟去重，重启会丢失去重记录。

图表保存节点 ID、样例版本和阶段键，点击坐标只在本地做命中测试。展开前再次检查节点与数据版本。旧版采集、处理、等待显示为 10、8、4 ms，新版为 10、9、16 ms。差值依次为 0、1、12 ms。选中等待显示只能说明差异集中在哪一段。缺少队列、fence、合成和显示时刻的记录，无法据此归因给 ISP 或某个驱动。

拖动滑块经过 `Session::preview → Workbench::setWait → forecast`。等待限制在 0 至 16 ms，预估总延迟为 `19 + 等待值`。在副本上替换最后一段，原始 35 ms 保持不变。假设各阶段串行且其余两项不变。真实流水线应按同一帧标识和统一时基对齐曝光、处理结束、入队、提交及实际显示，跨帧重叠的区间不能直接相加。

## 4　从输入事件到出图

[Display](../../src/display.cpp) 通过 `poll/read` 读取 evdev，输入上报可查 `drivers/input/evdev.c` 的 `evdev_read`。在 [UI](../../src/protocol_ui.cpp) 查看命中列表和绘制次序。按下后记录所属节点和指针起点。

**拖动吸附。** 工作台以 (2, 0) VU 为网格原点，横纵步长均为 3 VU，各卡片的默认左上角都落在格点上。[输入处理](../../src/protocol_main.cpp) 每次从按下位置重新计算两轴的连续坐标，`坐标 = 卡片起始坐标 + 指针原始像素位移 ÷ 每 VU 像素数`。拖动时实时预览最近的合法格点，恰好半格取较大坐标。宽高为 w、h 的卡片须满足 `0 ≤ x ≤ 160 − w`、`12 ≤ y ≤ 86 − h`。按 Esc 放弃预览，松手才提交一次 `move`。

网格只约束工作台拖动时的左上角。程序通过协议定位仍可按 1 VU 调整。按钮和开关按实际边界命中，滑块连续跟随指针，按业务需要取整到毫秒。字形、图表与媒体保留各自的内容精度。

光栅器在内存中合成整帧。`Display::State::draw` 通过 `pwrite` 向 `/dev/fb0` 写入。行跨度与颜色布局匹配时可连续写，否则逐行处理。沿[第 10 章的 DRM 链路](10-living-canvas.md)查 `drivers/gpu/drm/drm_fb_helper.c` 和 `drivers/gpu/drm/virtio/` 中的脏区上报与刷新。本地绑定变更可跳过树事务，显示端依旧整帧绘制。看到 `CP apply` 只证明提交结果，最终显示要检查帧内容。

## 5　复现实验与定位

**吸附实验。** 在 8 px/VU 下，从时钟初始位置 (116, 15) 向左拖 70 像素、向下拖 20 像素。连续位置为 (107.25, 17.5)，预览应落在 (107, 18)。先按 Esc，检查时钟回到原位且场景修订不变。重复拖动并松手，核对串口只出现一次 `CP move clock 107,18`，场景修订增加 1。

```sh
make test-host
make test-render
make test-protocol
grep -E 'Protocol ready|CP (discover|apply|selected|preview|move|alarm|reminder)' build/logs/protocol-serial.log
```

[自动化脚本](../../tools/test-protocol.py) 使用临时 ext4 盘和测试机专用 RTC，让周一东京时间 07:00 可重复出现。脚本点击处理段并移开指针，再追问“展开这里”。核对 `Detail process` 和 `canvas-protocol-point-and-ask.png`。随后键盘切换阶段，连续拖动滑块，检查推演区变化和原始两行像素保持不变，取消并确认闹钟，拖动时钟，清空和恢复视图，最后重启读回。`CP preview wait=11 total=30 source=35` 是本轮拖动结果。`alarm=1 minute=420 rev=1 core=1` 是重启读回，和画面上是否正好有弹窗分开核对。临时盘不影响 UTM。

串口提示 `Canvas questions unavailable.` 时先找 `Protocol ready` 和 `Questions unavailable`，检查是否进错虚拟机。图表无变化时先查 `Text.`、`Busy` 与固定状态，再看 `CP apply` 的 `status/err/op`。串口数值正确但画面有误时比较 `build/logs/canvas-protocol-home.png` 与 `canvas-protocol-preview.png`，核对字形表、裁剪范围与输入坐标。
