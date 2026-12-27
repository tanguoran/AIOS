# 28 · 一句话组合 Orbit 控件并打开公网网页

> 本文保留早期镜像的实测步骤。当前 Orbit 的 × 直接结束会话，在空地址框提交网址即可重开。F1 恢复已收起的界面。见[窗口操作](36-workspace.md)。

**范围说明。** 本章记录旧版 Orbit 专用实验。WA 只能选择四个方位、控件子集和顺序，控件大小及最终排版由 Orbit 实现。下文截图不能证明已实现[通用 A 模式](../canvas-a-refactor.md)。系统顶栏和输入球的最新变化见[第 29 章](29-canvas-overlay.md)。

2026-12-21，Apple Silicon，UTM 的独立 ARM64 来宾，Linux 6.18.7-aios-orbit，WPE WebKit 2.54.5-1。每台 2 核、2 GiB、1280 × 800。先看[操作方法](../../DEVELOPMENT.md#用自然语言打开公网网页)。此前的 [O1 至 O4](26-orbit.md) 验证三种接入，[W](27-orbit-web.md) 验证了 C 的公网能力。本次把同一个浏览服务接入 A 和 B。

## 实测问题和界面

测试在两台 UTM 来宾分别通过第二串口加载运行时凭据。使用 `deepseek-flash` 和项目的 OpenAI 兼容后端。测试输入通过第一串口的 `ask` 发送自然语言。实际布局由 DeepSeek 返回，宿主没有写入网页内容、控件声明或画布指令。运行中用 UTM 抓取显示器，观察系统来源、网页和按钮。所有站点均为公开资料。

### WA · 选择并排列原生控件

> 帮我打开 www.kernel.org，我想看内核版本。浏览器导航栏放在底部，后退、前进、刷新放在地址栏左边。

![DeepSeek 在 UTM 来宾中选择底部导航栏，显示 Linux 内核网站](orbit/public-A-bottom.png)

第一次得到 `bottom`，顺序为 `back,forward,reload,stop,address,go`。停止和刷新按加载状态互斥显示。按钮中没有执行地址或脚本。页面表面独占工具栏之外的区域。

> 把浏览器导航栏换到左侧竖排，地址栏放最上面，保留前进、后退和刷新。别重新加载网页。

[左侧重排截图](orbit/public-A-left.png)中顺序变为 `address,back,forward,reload,stop,go`。这次只重排，绑定和显示之间有一次短暂的 `content=0`，因为新尺寸的网页帧尚未抵达。网页按更窄的视口自动切到移动版导航。站点的宽表格仍会横向溢出，可以用外框的扩大按钮增加宽度。

> 现在帮我打开 www.kernel.org/doc/html/latest/translations/zh_CN/index.html

这次只提交导航，控件和顺序保持不变。关掉推理后，用鼠标扩大窗口，点左栏后退，再点前进。网页回到中文文档。竖向地址框只有一行，长路径只显示一部分，系统外框独立显示已提交域名。

![在关闭模型后通过左侧按钮返回内核中文文档](orbit/public-A-forward.png)

### WB · 选择 App 预绑定变体

> 帮我打开 Debian 官网，浏览器的导航栏尽量紧凑一点，把空间留给正文。

用户没有给出网址。模型提出 `www.debian.org`，选择 `app/orbit/NavigationBar@1.0.0` 的 compact 变体。来宾通过域名、网络和证书检查后显示 Debian 页面。模型由名称选择站点的结果可能错误，TLS 只能说明连接目标的证书检查通过。需要确定目的地时，请给出明确地址。

![UTM 中的 Orbit 预绑定紧凑导航栏和 Debian 首页](orbit/public-B-compact.png)

> 浏览器按钮看着有点小，导航栏改成正常大小，保留当前网页，不要跳转。

[切到 normal 后的页面](orbit/public-B-normal.png)保留原文档，控件高度由 32 改为 40 个物理像素，来自实验基线下的 4 VU 和 5 VU。关闭模型后在地址框输入 `www.debian.org/index.zh-cn.html` 并点击右侧箭头，[中文页面实测](orbit/public-B-manual.png)验证了地址输入、前往和实际导航的连线。

### 为什么不能只看一次 AI done

下表为最后一次构建后的 UTM 串口读数。记录时均为 `displayed=1 content=1 busy=0 error=none`。动作数是经过 Session 的导航命令，不代表 HTTP 请求数量。帧序号是采样值，不是帧率。

| 来宾与事件 | layout | actions | states | frames | document | shown_document |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| WA 首次同时绑定和请求 | bottom | 1 | 4 | 175 | 1 | 1 |
| WA 重排 | left | 1 | 4 | 351 | 1 | 1 |
| WA 仅要求打开文档 | left | 2 | 7 | 524 | 2 | 2 |
| WA 关闭模型后点后退、前进 | left | 4 | 13 | 806 | 4 | 4 |
| WB 绑定并访问官网 | compact | 1 | 5 | 252 | 1 | 1 |
| WB 改变密度 | normal | 1 | 5 | 253 | 1 | 1 |
| WB 关闭模型后手动提交 | normal | 2 | 8 | 411 | 2 | 2 |

- WA 第一次收到模型答复时，状态为 `actions=1 document=0 content=0`。此时只有导航受理证据。出现新文档、匹配的内容帧和实测像素后才认定打开成功。
- 第二次访问刚提交时仍能看到第一份文档。因此验证换页需要和上次文档号比较。重排反而希望动作和文档不变。
- 两台来宾都输入了 `在浏览器打开 http://127.0.0.1/`。本地拒绝，动作数和文档号没有改变。现有错误提示只说明需要完整 ASCII 地址，尚未细分协议错误与回环拒绝。
- 两台都执行了 `ai off` 并确认 `cloud=off key=missing` 后再测试手动操作。该命令不停止公网浏览。F2 只是隐藏，结束 WA/WB 的临时会话需要来宾正常关机。

## 一次打开操作的调用链

```text
小球或串口 ask
  → Conversation::command → prepareOrbit → WebIntent::prepare
  → ContextEngine::begin → bindingContract → web.access discover / reserve
  → IInferenceBackend → DeepSeek → 结构化结果 ui + open
  → installBinding → WebIntent::validate
      ├─ 有 ui → compileControls → Core bind / relayout → Browser configure / resize
      └─ 有 open → Browser::navigatePublic → Session::command → Core 核权
                 → web.sock → Web Runtime → WPE → HTTPS
  → WebKit 提交 → Session::pump → 原生合成 → bridgePresented
```

1. [输入处理](../../orbit/intent.cpp)将能够识别的单个明确地址换成 `targetA`，把真实地址留在本轮本机私有变量中。必须在 [Conversation](../../src/conversation.cpp) 创建上下文之前替换，这样获准的问题和真正发送的问题一致。此次 Orbit 规划使用当前问题、受限控件契约、当前工具栏信息和受控上下文。没有给模型网页读取、代点、脚本执行或任意工具调用能力。该识别器面向浏览问句，不是通用敏感数据过滤器。
2. 布局和导航分别判断。明确地址只允许原代号。具名官网仅允许受限的 ASCII 主页域名，不接受模型指定的协议、路径、查询参数或端口。普通布局没有导航许可。顶层重复字段、越权目标、嵌套脚本、跨模式声明或过期交互会被拒绝。已绑定工具栏可以接受只有导航的请求。
3. [Bridge](../../orbit/bridge.cpp)检查窗口可见性、交互序号、文档代次和连接。先检查完整声明，再绑定和设置视口。首航不能等第一张网页帧，否则永远无法触发引擎首载。绑定成功不承诺网络成功，失败时已有工具栏可以手动修正地址。
4. [Core](../../src/core.cpp)检查受信进程、启动模式、独立 public 标志、已绑定状态、递增动作号和一次性许可。Core 只接收动作类型和序号，不接收完整网址。目标限制分别由本地意图、[Session](../../orbit/session.cpp)、[Runtime](../../orbit/runtime.cpp)和[网络代理](../../orbit/egress.cpp)执行。用户操作也会消费尚未使用的授权，结束对话会撤销未用许可。一个模型结果不能靠重画或恢复再执行一遍。
5. 页面经共享内存传给 UID 1000 的 L6，WA/WB 的原生控件直接由系统绘制。W 则由 UID 1001 合成整窗。两种路径对画布都只有一块可见内容表面。标题栏取自已提交的本地会话，模型输出的字符串不会直接成为连接状态。实际写帧回执并不等同物理扫描证据，也没有消除 WPE 内部快速换页的全部帧归属问题。

## 从 IPC 追进 Linux 内核

[Surface 实现](../../orbit/surface.cpp)的 `AF_UNIX/SOCK_SEQPACKET` 连接保持控制消息的边界。控制消息传配置号、动作和帧序号，像素保存在服务端分配的共享缓冲中。网页进程不需要访问系统 framebuffer。若熟悉相机管线，可以把一次 Configure 对照流配置变化，把 Release 与最终 Presented 分开观察。

以下行号在编译使用的 Linux 6.18.7 源码中核对。

| 系统调用 | 内核路径 | 观察点 |
| --- | --- | --- |
| getsockopt | `net/socket.c:2397 do_sock_getsockopt`，`net/core/sock.c:1890 SO_PEERCRED`、`:1905 SO_PEERPIDFD` | UID/PID 和进程句柄来自内核，不能由模型字段指定 |
| sendmsg | `net/socket.c:2699 __sys_sendmsg`，`net/unix/af_unix.c:2540 unix_seqpacket_sendmsg` → `:2097 unix_dgram_sendmsg` | 消息边界、辅助数据和队列 |
| recvmsg | `net/socket.c:2908 __sys_recvmsg`，`net/unix/af_unix.c:2559 unix_seqpacket_recvmsg` → `:2689 unix_dgram_recvmsg` | 检查控制包长度、代次和接收的文件描述符 |

## 复现与回归

按 [开发手册](../../DEVELOPMENT.md#用自然语言打开公网网页) 的命令连接目标实例。通过 `python3 -B tools/utm-orbit.py WA console 'ai orbit status'` 查看状态，WB 更换模式名。首次出现 bound 但没有内容时先查 service、actions、busy 和 error。不要对一个未明确失败的请求立即重发。检查显示时比较 document、shown_document，并查看来宾实际窗口。

```sh
make orbit-build
make test-orbit-intent
make test-orbit test-orbit-extra test-orbit-web
make test test-render test-protocol test-cloud test-canvas02 test-assist
```

以上回归均已通过。宿主测试覆盖显式地址脱敏、解析边界、单站限制、目标替换、重复字段、否定和 A/B 权限。打包测试覆盖六种配置与模拟串口握手。宿主的测试声明只用于解析器断言，没有发送给真实来宾。`test-orbit-web` 为 W 的真实公网临时盘回归。WA、WB 的真实模型测试独立于默认测试，可能计费。最终镜像 SHA-256 前缀依次为 Image `219e7cfe8cb9`、rootfs `aac51efc3647`、web.img `fa1d0ceab683`。

限制沿用 [W 公网实验](27-orbit-web.md)。单个临时标签、英文地址输入、IPv4 域名和 HTTPS 443。网页脚本仍能向外发送请求。AI 组合范围限于已核准的导航控件和页面表面。本轮未实现网页内容理解、表单代填、自动登录或完整的通用 Canvas Protocol 0.3。
