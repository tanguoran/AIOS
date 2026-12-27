# 26 · Orbit 从第一帧到可重排的浏览器

> 本文保留早期镜像的实测步骤。当前 Orbit 的 × 直接结束会话，在空地址框提交网址即可重开。F1 恢复已收起的界面。见[窗口操作](36-workspace.md)。

2026-12-21，macOS Apple Silicon，Lima 1.2.1 内的 ARM64 Debian 编译机，Buildroot 2026.02.3，Linux 6.18.7。QEMU 与 UTM 分开验证，来宾 2 核、2 GiB、1280 × 800。查看[启动方式](../../DEVELOPMENT.md#在-utm-使用-orbit)、[目标设计](../orbit.md)和[原始采样与哈希](orbit/qemu.json)。

**先看实测。** 下面是 UTM 主显示器原始截屏。左侧的文字、链接、表单和计数由来宾 WPE WebKit 渲染，左侧导航由模型选择原生控件和动作，右边的单帧时长对照来自另一次模型调用，经 Canvas 0.2 提交。对照图按帧率换算，未测量相机。

![真实 WPE 页面、左侧原生导航与旁边的原生对照图](orbit/a-left.png)

## 四个实验分别证明了什么

| 步骤 | 操作与证据 | 仍需区分 |
| --- | --- | --- |
| O1 进程与合成 | 利用 [App Surface](../../orbit/surface.cpp) 把真实页面放在画布内。UTM 点击、键盘、页面脚本、原生相邻内容都能工作。QEMU 额外检查滚轮、窗口缩放、收起、回收和重开 | Headless 指引擎不独占显示器，用户看到的是 AIOS 来宾的合成画面 |
| O2 完整 App C | 无凭据开机。点 Open local site、Advance frame、输入 `orbit focus`，点链接再后退。关窗独立确认，F1 后为空会话。[输入截图](orbit/c-private.png) | 串口只返回 `Orbit mode=C private=1`。部分后退问法在本地提示手动操作。内部无模型业务目录 |
| O3 预绑定 B | 真实 DeepSeek 选择 `app/orbit/NavigationBar@1.0.0` 的 compact 变体。绑定后动作计数 0。关闭推理，编辑地址再点前往，点页内链接和原生后退。[返回截图](orbit/b-compact.png) | 由原生代码展开限定模板，AI 无法修改内部动作。没有用宿主脚本发浏览器声明 |
| O4 自由绑定 A | 真实 DeepSeek 选择[底部布局](orbit/a-bottom.png)，展示后关闭推理，手动输入地址、回车紧接着点前往、点链接、后退、更新脚本计数。再连接修改为左侧，地址栏上移。网页计数仍为 1 | A 的目录不含 B 模板。仅限已审核的单标签地址框、按钮和页面表面，位置为上下左右四边。完整 0.3 和任意第三方绑定尚未交付 |

### 自然提问和可观察结果

每次调用只经运行中的对应 UTM 第二串口加载凭据，模型为 `deepseek-flash`。普通提问在第一串口使用 `ask`。操作脚本仅向 UTM 发送测试键鼠、串口命令与截屏请求。测试网页的 JavaScript 更新页面内的计数，不能调用画布。

1. B 使用“我想用浏览器读网页，导航栏紧凑一点，多留些地方给正文。”结果为 `layout=compact bound=1 actions=0`。绑定回执先于实际显示，下一次状态查询才见 `displayed=1`。
2. A 使用“我想用浏览器读网页，地址栏和前进、后退、刷新都放在底部。”编译后的顺序为 `back,forward,reload,stop,address,go`。停止与刷新按忙闲状态互斥显示。页面占其余区域。
3. 两台机器分别关闭推理并收到清除回执，输入相同的本地地址。返回时两边均为 `actions=2 document=3 back=0 forward=1 content=1 error=none`。原生动作是提交地址和后退。中间的链接由引擎处理，所以有三份顶层文档。一次回车加一次按钮没有产生双重提交。
4. 重新连接 A，提问“浏览器的导航栏换到左侧竖排，地址栏在最上面，保留前进、后退和刷新，别重新加载网页。”新顺序为 `address,back,forward,reload,stop,go`。重配时短暂 `content=0`，新帧到达后变为 1。前后 `actions=2 states=10 document=3` 一致。Frame 1 与 Buffer 1 保持。
5. 另问“我在左边读资料，右边只剩约 34 VU 宽。我想随时对照 30 fps 和 60 fps 的单帧时长，右侧竖着放就好。”得到 `canvas_inspect → canvas_discover → canvas_apply committed`，随后 `CP frame written rev=1` 与 `presentation=shown evidence=verified`。右侧为 33.33 和 16.67 ms。该轮主动给了宽度提示，不能据此推断模型自动读到了网页。最后 `ai off`，核对 `cloud=off key=missing`。

## O1 · 共享缓冲的所有权

```text
WebKit WebProcess → WPEView → Web Runtime (1002)
       │
       └─ web.sock  共享页面帧 ↔ 输入、配置、状态和确认
          ├─ C   Orbit (1001) 合成导航与网页 → app.sock → L6 (1000)
          └─ A/B L6 (1000) 自己合成导航与网页
                       ↓
             画布外框、系统弹窗、光标 → fbdev → VirtIO GPU → UTM
```

从相机流水线理解，WPE、跨进程传输和最终显示各有自己的缓冲及完成条件。见[平台适配](../../orbit/engine.cpp)、[服务循环](../../orbit/runtime.cpp)、[整窗合成](../../orbit/main.cpp)、[宿主](../../orbit/host.cpp)。

1. 初始化 Headless、软件渲染、临时网络会话。收到 SHM 帧后验证尺寸和步长，复制可用行。C 初始页宽 928、高 472，实测 stride 为 3712 字节。进程间另用 XRGB8888，不能让引擎对象跨进程悬挂。
2. 本地 `AF_UNIX/SOCK_SEQPACKET` 保留消息边界。核对 `SO_PEERCRED`、root 写的启动 PID 和 `SO_PEERPIDFD`。服务端分配两个 `memfd_create` 槽，固定长度，防止扩张与截短，`SCM_RIGHTS` 传描述符。每槽上限 1280 × 800 × 4 字节。接收方只读映射，生产方可写。
3. 新配置需要新确认。宿主检查代次、序号、槽号、票据、尺寸、步长，再复制为本地快照。Release 表示可以复用该槽。Presented 在写帧成功后回传。C 还要把整窗帧对应回正确的网页帧。该路径有复制，Presented 也不能证明物理屏幕已经扫描到这一行。
4. `evdev → Host::input → Browser::input → Engine::input`。焦点和命中依据已写出的布局。工具栏与网页只选一条路径。缩放预览结束后再重配。输入失焦、隐藏或取消时撤销捕获，尺寸尚未确认时不向内容投递。外框按整数 VU 定位，初始 117 × 72 VU，拖动吸附 3 VU，网页文字保持自身精度。

### Linux 6.18.7 调试入口

在编译机的 `~/aios/orbit-build/linux-6.18.7` 中跟读下列位置。行号对应本次源包。

| 问题 | 系统调用与内核路径 |
| --- | --- |
| 谁创建像素内存 | `memfd_create` 在 `mm/memfd.c:496`，随后 `ftruncate`、`fcntl(F_ADD_SEALS)`、`mmap(MAP_SHARED)` |
| 文件描述符如何过进程 | `sendmsg` 进入 `net/unix/af_unix.c:2540 unix_seqpacket_sendmsg`，再到 `unix_dgram_sendmsg` 与 `unix_attach_fds`。接收时跟 `unix_detach_fds` 和 `net/core/scm.c:356 scm_detach_fds`。进程内整数编号可以不同 |
| 如何判断连接者还活着 | `getsockopt` 的 `SO_PEERPIDFD` 见 `net/core/sock.c:1905`，用 `poll` 检查退出状态。另见 [Core 对端身份](../../src/server.cpp) |
| 为什么 Web 可以只看见回环网络 | `unshare` 走 `kernel/fork.c:3079 ksys_unshare`。单独挂载树中执行 `mount(MS_MOVE)`，见 `fs/namespace.c:3509 do_move_mount` |
| 谁回收退出后的沙箱辅助进程 | `prctl(PR_SET_CHILD_SUBREAPER)` 见 `kernel/sys.c:2679`。再跟 `kernel/exit.c:636 find_new_reaper`、`forget_original_parent` 和 `do_wait` |

## O2 · 隔离和故障复盘

[启动器](../../orbit/launch.cpp)只在专用来宾工作。验证第二块虚拟盘的 ORBITWEB 标签，挂载只读 ext4。浏览服务私有挂载、网络、IPC、UTS 命名空间。站点进程 UID 1003 只监听该网络里的回环接口。Web Runtime 只绑定需要的路径并降至 1002，临时目录用 tmpfs。AIOS 的 HTTPS 路由和凭据留在外部。WebKit 沙箱未关闭。来宾有无障碍总线连接警告，本轮没有验收辅助技术。

- 第一次启动在 `pivot_root` 返回 EINVAL。initramfs 是初始根，改在私有挂载树将新卷移动到根后 `chroot`。编译机另发现只读 proc 阻断沙箱建立 UID 映射。来宾使用单独的 `hidepid=2` proc。普通 AIOS、宿主机启动配置和用户数据盘均不需要改变。
- 第一次关窗，剩余一个进程、256 KiB RSS、4 个描述符。测试站点增加父 PID 检查和有界轮询。后续一轮仍有三个进程条目，RSS 与 FD 已为零。监督进程改为子进程回收者，逐个 `waitpid`。最终四次释放都得到 `remaining=0 rss_kib=0 fds=0`。F1 重开由宿主发出单次请求，核对文件所有者、模式和 PID，创建新连接，无历史重放。
- UTM C 实测非许可路径显示 Address blocked。`/redirect` 最终显示 `/buffers`。慢页加载期间点击停止，保留以前的文档，编辑框仍可显示尝试输入的地址。外框显示本实验固定的允许来源，不能据此用于任意网站身份判断。网页错误、来源和草稿要分开读。

### 单独终止网页进程

[故障测试](../../tools/test-orbit-fault.py)只对临时 initramfs 副本追加一次性探针。实测浏览服务和宿主网络命名空间不同，服务根内没有 `/dev/fb0`、`/dev/vda`。受测 WPEWebProcess 的 UID 为 1002，`NSpid` 为 99 和 2，`NoNewPrivs=1`，`Seccomp=2`。这些数值证明本次进程启用了过滤且处于嵌套 PID 命名空间，不能单独证明所有安全策略完备。

探针只选择本轮来宾内匹配身份和沙箱条件的 WPEWebProcess。退出后 `result=process document=2`，原图消失，显示 Page unavailable。串口仍响应，F2 和 F1 能切换画布与窗口。用户确认关闭并重开，没有新增导航，点打开后重新拿到真实页面。串口与截屏在 `build/logs/orbit-fault/`。该探针不打入任何 UTM 包。

## O3 与 O4 · 控件如何接上真实业务

[会话入口](../../src/conversation.cpp)根据模式、意图、上下文及用户偏好决定是否进入浏览布局请求。[桥接层](../../orbit/bridge.cpp)先向 Core 发现当轮可用的契约。模型请求只使用布局约束、已有控件顺序、标签别名和用户这句话，不拼接网页、历史、输入草稿或可执行脚本。上层仍通过 `IInferenceBackend`，本轮是结构化 JSON 返回，未启用通用 MCP 服务。

[声明编译器](../../orbit/controls.cpp)拒绝重复字段、越界声明、伪造标签、未知动作、重复路由、B 修改内部事件、A 引用整栏模板。A 接收 4 至 7 项声明，B 只接收 tab、ref、variant。两者都编译为 Controls。已有窗口重新布局先检查可见性、连接和交互代次，再经过 Core 的 relayout，保持同一标签和已受理动作序号。

一次地址提交依次经过 [Browser::activate](../../orbit/browser.cpp)、[Session::command](../../orbit/session.cpp)、[Core::dispatch](../../src/core.cpp) 和独立 Web Runtime。浏览器合并同一草稿修订的回车与按钮。A/B 向 Core 只提交启动模式、动作编号和动作类型，Core 核对受信运行时、绑定状态和递增序号。真实地址由本地 Session 发给 Web Runtime，服务重查地址与 GET 策略。C 则由私有客户端自己派发。Core 不在逐帧或按键路径上。

`WEBKIT_LOAD_COMMITTED` 推进文档代次，即使刷新同一地址也使旧帧失效。服务清除待发图像并记录已提交帧的上界 after。接收端只接受超过该边界的后续图像，确认呈现后才恢复输入。这个边界覆盖本地传输队列，WPE 内部缓冲不携带 AIOS 文档编号。加载完成和采到有意义的像素必须分别检查。UTM B 复测时过早点击曾只得到空白帧，等标题出现再点击才到达第二页。

## 测量与复现

| 独立 QEMU HVF 指标 | 样本 | 中位数 | P95 |
| --- | ---: | ---: | ---: |
| 启动请求到观察到首页 | 3 | 3114.766 ms | 3265.129 ms |
| 松开打开按钮到首页 | 3 | 1558.953 ms | 1726.764 ms |
| 松开 JS 按钮到远处 Buffer 标签改变 | 30 | 134.768 ms | 206.107 ms |
| 相关进程 RSS 之和的采样峰值 | 3 | 504700 KiB | 523496 KiB |

每次启动新 QEMU 与临时对象盘，宿主缓存可能已热。启动时长含准备盘、就绪轮询和测试输入。交互从 QMP USB 松键请求算到首张匹配的 screendump 完成，包含轮询与抓帧成本。P95 用最近秩，小样本只能作本机基线。RSS 每约 100 ms 对 UID 1001 至 1003 汇总，会重复计入共享页，未包含 L6。三次初始会话记录的 rendered 为 32、41、121，未复制的帧为 0、0、2。这里记录引擎回调与复制之差，不能视作显示端丢帧率。

```sh
make orbit-build
(cd out/orbit && shasum -a 256 -c SHA256SUMS)
make test-orbit
make test-orbit-extra
make test test-render test-protocol test-cloud test-canvas02 test-assist
```

- [构建入口](../../tools/orbit-build.sh)只传源文件和[锁文件](../../orbit/packages.lock)。独立实验内核从已校验的 6.18.7 源包编译。静态系统复用项目 musl 交叉工具链。浏览二进制单独链接 glibc，运行卷使用 197 个 Debian ARM64 或通用包，开发与运行共 297 个。卷容量 896 MiB。首次需要源站仍能提供锁定版本。这里验证了本机已有包缓存和导出校验，未验证空缓存跨时间按位重建。
- [宿主测试](../../orbit/test-controls.cpp)验证拒绝分支和命中，Linux [传输测试](../../orbit/test-surface.cpp)覆盖 20 次重连、尺寸、错误包、身份与描述符回收。[基础来宾测试](../../tools/test-orbit.py)在 `build/logs/orbit-test/` 保留串口与像素。[扩展测试](../../tools/test-orbit-extra.py)在 `build/logs/orbit-extra/` 记录三轮。查 `Orbit state` 区分动作、加载与文档，查 `orbit-engine:` 看步长与复制，查 `Orbit closed` 核对释放。
- [UTM 工具](../../tools/utm-orbit.py)核对包路径、UUID、镜像摘要与串口。第一串口 `ai orbit status` 只在 A/B 输出脱敏状态。C 的原始内部动作不会通过这个命令公开。问答完成、控件已绑定、像素已显示、网页已提交分别取证。
- 未覆盖公网和真实 TLS 故障、任意站点来源栏、浏览服务和合成器同时中断的恢复矩阵、授权选区、持久登录、中文网页输入法、多标签、开放式应用安装、Wayland 和 XWayland。当前控制仅限本轮单窗口，不能据此推断第三方代码可安全加载。
