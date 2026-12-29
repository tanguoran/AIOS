# 24　HTTP 200 之后，怎样恢复回答并避免重复操作

2026-12-21，AIOS v0.0.6，Linux 6.18.7 ARM64。重点是区分响应结束、工具执行、场景发布和实际写帧。一次问答可以有多次 HTTP 请求，一个响应也可以带多个工具调用。

## 最初的故障

上一个版本的 UTM 原生窗口报 `AI error: protocol http=200 requests=2 tools=3`。第一次响应已让本地分发三个调用，第二次在用户态解析时失败。现场的画布修订为 7，未保留完整响应或工具参数。旧版把多种失败合并成 `protocol`，无法事后判明具体分支。后面观察的自然异常与故障注入分开计数。

## 数据流与所有权

```text
串口 ask 或小球
    → Conversation::command 建立一次授权、交互代次与截止时间
    → launch → pthread 工作线程 → CloudAPIBackend::generate
    → libcurl → receive → Stream::feed → event → complete
    → tick 回收线程 → dispatchCalls 整批检查 → execute
    → 候选场景检查 → 提交和回执 → 本地帧输出
    → 下一次模型请求收尾，或直接给出本地回执
```

[解码器](../../src/inference.cpp)只在完整校验后返回可用的工具列表。回调中的文字属于临时增量。图形事件线程持有 [Conversation](../../src/conversation.cpp) 和[当题恢复状态](../../src/turn_recovery.hpp)。工作线程借用本次请求，在完成信号和 `pthread_join` 后才允许主线程改写请求或清除密钥。画布由本地事件线程更新，模型、网络回调与测试工具都没有帧缓冲访问权。

- **提交前**　只对允许恢复的 HTTP 200 协议错误续问一次。要求没有可见正文，没有待保留初稿，交互与场景未变，剩余时间充足。保留原消息和工具回执，丢弃坏流，更新系统指令，撤销本题剩余的一次性授权。额外请求可能计费，600 秒总期限保持不变。超时、撤销、普通 HTTP 拒绝与未知网络错误不自动重发。服务端明确拒绝过长的请求时，另按[会话历史](../context-engine.md#会话历史)缩短旧问答。
- **续问时**　从工具目录中移除本题已尝试的名称和 `system_status`。即使服务忽略目录，仍先验证整个批次。新 ID、修改参数、合法工具后夹带重复调用、同批重复名称均不能绕过。续问允许尚未用过的工具，已有回执沿用，不重复执行获取回执的操作。再次损坏或超时即停。
- **提交后**　缓冲收尾文字至流完整结束。若失败，直接报告本地提交结果，无需新的 HTTP 请求。已终止绘制且未提交的场景显示否定回执，不能因收尾出错重开绘制权限。用户取消与权限撤销优先。清屏不会删除业务对象。
- **边界**　这里保护单次问答的错误恢复。新一轮提问、来宾重启或未来外部服务已处理但未返回确认的交易，需要在相应业务端另做幂等键与状态核对。按工具名阻止重复会限制同一工具在恢复期间执行另一项不同操作。

## 绘图参数损坏时的续问

2026-12-22 增加了绘图专用的编码恢复路径。它使用同一轮已有的一次续问机会。仅当完整 SSE 的唯一调用为 `canvas_apply`、参数无法解为对象、此前检查画布成功、目标需要绘制、本轮尚无写操作尝试且仍有该权限时，才改用 `json_object` 请求。缺少终止标记、混合调用、已拒绝的提交和其他工具不会进入这条分支。

请求保留原问题、检查回执和当前白板摘要，省去工具外壳。模型返回含三项版本号和 `ops` 的一个对象。主线程复用参数大小、深度、重复键、目标别名、权限、版本、试绘和写帧检查。失败流不会被拼接、猜补或执行。成功后将固定状态和新帧摘要交给模型收尾，原始方案不会作为回答显示。测试入口见[自定义绘图](33-windows-cross.md#验证白板上的自定义绘图)。

## 定位入口

在关闭云端或提下一个问题之前运行 `python3 -B tools/utm-canvas02.py status` 和 `python3 -B tools/utm-canvas02.py inspect`。只在本机保留一轮固定码与计数。不要把整段响应、工具参数、原始请求头、密钥或推理过程写进诊断。

| 观察 | 含义 |
| --- | --- |
| `last_issue`、`last_outcome`、`last_http` | 协议细分码或错误类别、最终处理结果、最后请求状态。例如缺少结束标志后又收到重复调用，分别是 `missing_done`、`replay_blocked` 和 200 |
| `last_requests`、`last_tools`、`last_applies`、`last_commits`、`last_apply` | 已启动请求、已分发工具、画布提交尝试、确认成功次数、最近一次画布回执。检查与发现也计入工具 |
| `resumed`、`local_receipt`、`dropped_done` | 是否进入续问、是否使用本地回执、实验是否实际丢弃终止标记。没有收到标记，最后一项就保持 0 |
| `scene_rev`、`display_revision`、`display_ready`、`display_input` | 场景修订、最近写帧修订、写帧状态和本地交互代次。只看修订相同无法排除重复尝试，还要同时看调用计数 |
| `missing_finish`、`missing_done`、`truncated_event`、`finish_length` | 缺少结束原因、缺少流结束标记、末事件不完整、模型因长度停止 |
| `tool_markup`、`args_json`、`tool_id`、`tool_meta` | 内部工具标记进入正文、参数 JSON 非法、ID 问题、元数据不合规 |
| `args_limit`、`batch_limit`、`event_limit` | 单工具参数超 64 KiB、同响应参数合计超 128 KiB、SSE 事件超限。累计正文超限仍为 `limit` |

[参数预算](../../src/ai_limits.hpp)以 UTF-8 字节计算。单响应最多 8 个工具。单 SSE 事件 512 KiB、成功流累计 64 MiB、请求正文 16 MiB。临时 Prefab 定义数组仍为 8 KiB。宿主和来宾入口、模型提示、发现结果及实际校验同步。大响应可以由多个事件承载，工具参数按拼接后的 UTF-8 字节计算。

## 实验一　宿主和独立 ARM64 QEMU

在项目根目录执行以下命令。推理解码器直接使用测试中的合成事件。来宾实验使用临时盘、测试 CA 和本地 HTTPS 服务，只有只读工具，不会联系真实模型。

```sh
make build
python3 -B tools/test-utm-text.py
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -fno-exceptions -fno-rtti \
    -I.cache/json/include -Isrc tools/test-inference.cpp -lcurl -o out/host/test-inference
out/host/test-inference
make test-assist
make test-recovery
python3 -B tools/test-tool-chain.py
python3 -B tools/test-boot.py
```

- [宿主测试](../../tools/test-inference.cpp)验证单参数 32768 字节通过、32769 触发 `args_limit`，合计 65536 字节通过、65537 触发 `batch_limit`。覆盖 SSE 分片、结束原因、真实缺失与主动丢弃的区别。串口脚本 10 项、三种倍率的布局检查通过。首轮宿主沙箱禁止临时 Unix 套接字，改在沙箱外使用独立临时目录后，2 项打包、9 项 Shell 和 6 项 IPC 通过。
- [异常夹具](../../tools/test-recovery.py)共 10 个场景、23 次本地 HTTPS 请求。读时间成功后丢失结束标记，原始回执完整保留，第三次请求完成回答，`tools=1`。服务改用新 ID 重提旧调用，以及在重复项前插入合法检查时，均得到 `replay_blocked requests=3 tools=1`。合法前缀也没执行。再丢一次结束标记时停在第三个请求。首包损坏可恢复，已有正文不重发，HTTP 401 不重发，恢复中能取消，下一问仍能处理用空白填充到 32768 字节的只读检查。
- 另一次测试模拟先输出空白，再跨两个 SSE 事件混入内部工具标记。确认 `recovery=resume detail=tool_markup`，工具总数 1，最终收到 `Finished.`，没有泄漏内部标记。旧的 8 次请求、14 次只读工具长链及串口启动、持久对象重启回归也通过。

## 实验二　UTM 与真实 DeepSeek

使用 **AIOS Canvas 0.2**，曾经的相机样例、预写卡片、宿主绘制请求和场景重放均未参与。来宾使用 `deepseek-flash`、`visuals=adaptive`、90 秒单请求与 120 秒整题期限。使用显式串口实验的目的，是在模型真正完成画布提交后稳定地制造一个末尾错误。故障开关仅在受信来宾 Shell 的该道问题有效，不能通过自然语言开启，也不会发给模型。它只在接收到实际的结束标记时将其忽略。诊断为 `dropped_done=0` 时不能声称完成注入。

### 复现实验

已获准真实调用时才执行以下命令，可能计费。使用已停止的专用包运行 `make utm02` 后在 UTM 启动，等到网络就绪。先确认是空测试画布。中间不清空视图，观察开关前后状态。输出是动态生成的，排布、调用次数和是否首次成功均可能变化。

```sh
python3 -B tools/utm-canvas02.py status
python3 -B tools/utm-canvas02.py inspect
make connect02
python3 -B tools/utm-canvas02.py timeout 90000
python3 -B tools/utm-canvas02.py verify-recovery '明天外拍，我只需要核对三件东西：电池、存储卡、镜头。我想每放好一件就记一下，别漏了。'
python3 -B tools/utm-canvas02.py status
python3 -B tools/utm-canvas02.py inspect
# Use Tab and Space in UTM to select the battery before continuing.
python3 -B tools/utm-canvas02.py ask '一帧相机预览依次用了采集 10 ms、处理 8 ms、等显示 16 ms。让我先比较这三段，再自己揭晓合计和最慢的一段。越简洁越好。'
python3 -B tools/utm-canvas02.py status
python3 -B tools/utm-canvas02.py inspect
python3 -B tools/utm-canvas02.py off
python3 -B tools/utm-canvas02.py status
python3 -B tools/utm-canvas02.py inspect
```

### 四次真实提问

| 镜像和问题 | 请求 / 工具 | 尝试 / 提交 | 观察结果 |
| --- | ---: | ---: | --- |
| 中间版，相机耗时 | 3 / 3 | 1 / 1 | 正常提交，收尾正文提前说出了答案。交互教学效果有缺陷 |
| 中间版，外拍核对 | 4 / 3 | 1 / 0 | `canvas_apply suppressed`，随后 `protocol http=200 detail=tool_markup`。未触发模拟丢包，`dropped_done=0`。旧场景修订仍为 1 |
| 最终版，外拍核对 | 5 / 5 | 2 / 1 | 第一次参数无效，纠正后通过。**提交后**主动省略流结束标记，出现本地回执。只有一个新增根 |
| 最终版，相机耗时 | 4 / 4 | 2 / 1 | 普通提问，首次参数无效，修正后一次提交。正常收尾，未提前揭晓，没有继承故障开关或恢复状态 |

中间版暴露了两个问题。终止绘制后，内部工具标记可能进入普通正文。先到的空白字符也可能导致可见文字判断过早成立。最终版在终态缓存收尾文字，流失败则依据本地回执明确报告是否提交。尚可续问时忽略纯空白，普通文字仍受保护。相同的自然异常在最终版没有再次自发出现，空白和标记分片由本地 HTTPS 夹具验证。没有证据证明用户最初的旧版故障一定也是这一类。

### 判定是否重放

最终版外拍实验按顺序观察到以下脱敏记录。第一条检查和第二条检查均在成功提交之前。只有参数无效的操作被修正，提交后的错误没有引发下一次工具调用。

```text
[canvas_inspect ok] [canvas_discover ok] [canvas_apply rejected] [invalid_request]
[canvas_inspect ok] [canvas_apply committed] [proof_passed pass=0]
CP frame written rev=1 interaction=0
画布更新已提交。云端回复未完成，未重复执行操作。
AI recovered. recovery=local detail=missing_done http=200 requests=5 tools=5 applies=2 commits=1 last_apply=committed dropped_done=1
```

1. 新启动时场景与显示修订都是 0，0 个视图。本地回执后 `last_commits=1 resumed=0 local_receipt=1`。场景和显示修订均为 1，只有一个 18 × 24 VU 的清单，含标题、分隔线和三个开关。UTM 实际窗口也只显示一份清单。
2. 窗口坐标点击接口不可用，改用 UTM 原生键盘 Tab 与空格。电池开关由灰变蓝。读回请求、工具和提交计数不变，`display_input` 从 0 变 1，场景和显示修订仍为 1。
3. 下一题相机耗时按自然语言自动生成 44 × 33 VU 的视图，包含 6 个图元。两个视图左上角分别为 (71,36)、(92,33)。`last_issue=none last_outcome=done dropped_done=0`，场景和显示修订均为 2。电池仍选中。用时数据来自用户问题，不是设备采样。
4. `off` 后确认 `cloud=off key=missing turns=0 share=off`，上一轮诊断已清空。用键盘选择镜头并揭晓耗时。电池、镜头开启，存储卡关闭。右侧显示合计 34 ms，最慢为等显示 16 ms。最终 `adaptive_views=2 display_ready=true scene_rev=2 display_revision=2 display_input=3`。

## Linux 调试入口

- 串口输入经 `drivers/tty/serial/amba-pl011.c` 的 `pl011_int` 和 `drivers/tty/n_tty.c` 的 `n_tty_read` 进入 Shell。问答使用 `AF_UNIX/SOCK_SEQPACKET`，在 `net/unix/af_unix.c` 的 `unix_seqpacket_sendmsg`、`unix_seqpacket_recvmsg` 看消息边界。身份校验见 [Questions::pollOne](../../src/canvas_questions.hpp)。
- `poll` 可在 `fs/select.c:do_poll` 观察，接收路径经 `net/socket.c:sock_recvmsg` 与 `net/ipv4/tcp.c:tcp_recvmsg`。TLS 解密、SSE 拼接、结束标记识别与提交策略都在用户态。此次故障注入只省略了解码器看到的标记，TCP 和 TLS 均未被破坏。不要把 HTTP 200 当作一次画布写入成功的证据。
- 本地操作通过 `drivers/input/evdev.c:evdev_read` 进入 [Session::keyboard](../../src/protocol_main.cpp)，由本地事件绑定更新状态。写帧经 [Display::present](../../src/display.cpp) 与 `fs/read_write.c:ksys_pwrite64`。先比对场景修订与写帧修订，再看输入代次。断点实验只用临时凭据和测试镜像，不转储真实会话内存。
