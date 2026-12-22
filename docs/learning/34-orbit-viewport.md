# 34　Orbit 的窗内界面与原生 App 架构

本篇记录第一次拆分。后续已移除四向 A 兼容声明和应用专用绘制。当前入口、能力与实测见[学习记录 35](35-native-canvas.md)。

2026-12-22　Windows 原生 QEMU，x86-64 与 ARM64

## 当前结论

Orbit 是 AIOS 自带的原生应用，网页由 WPE WebKit 提供。按[应用框架](../application-framework.md)和 [A 模式设计](../canvas-a-refactor.md)检查，**已经有可用的单标签绑定，通用 A 仍只实现一部分**。改变界面时可以复用标签和浏览会话。业务能力、界面状态、绘制和输入还没有完全拆开。

| 设计项 | 已实现 | 当前差距 |
| --- | --- | --- |
| Object 对象 | 浏览会话保留活动页面、历史和状态，`tabA` 是授权范围内的别名 | 单个临时标签，尚未实现跨会话持久对象身份和通用生命周期 |
| Capability 能力 | Core 审核发现、绑定、重排、单次导航与动作序号。页面、输入和按钮有类型检查 | 端口来自 [Orbit 适配器](../../orbit/controls.cpp)，还没有跨应用的动态端口注册和订阅 |
| Prefab 预制件 | `app/orbit/NavigationBar@1.0.0` 提供普通和紧凑变体。A 可直接选用，B 限定变体 | 一次选整套导航或一组自定义节点。暂时不能把预制件拆开、嵌套或与自由节点混排 |
| View 视图 | 通用代码校验窗内几何和样式，页面表面与独立控件可分别摆放，控件可以隐藏，整体随窗口缩放 | 入口仍为 `orbit_layout`，控件绘制、命中和编辑仍有浏览器专用代码。尚未接入通用图元树、条件显示和跨应用绑定 |

## 实际运行路径

```mermaid
flowchart LR
    AI["L5 模型 · 决定呈现方式"] -->|"orbit_layout"| Bridge["Conversation 与 Orbit Bridge"]
    Bridge --> Check["Canvas 局部场景校验"]
    Check -->|"可修正错误与剩余次数"| AI
    Check -->|"类型与范围合法"| Ports["Orbit 适配器 · 单标签端口"]
    Ports -->|"绑定或重排"| Core["L4 Core"]
    Core -->|"允许"| UI["L6 宿主 · Browser 与 Host"]
    UI -->|"新帧与场景摘要"| AI
    User["用户输入"] --> UI
    UI -->|"控件动作"| Core
    AI -->|"orbit_open · 单独校验站点"| Core
    Core -->|"获准的浏览动作"| Session["Orbit Session"]
    Session <-->|"本机套接字与共享帧"| Web["独立 web-runtime · WPE WebKit"]
    Session -->|"页面帧"| UI
```

常规 A/WA、B/WB 的 [Host](../../orbit/host.cpp)、[Bridge](../../orbit/bridge.cpp) 和 [Browser](../../orbit/browser.cpp) 在来宾 `aios-protocol` 进程中。网页服务由[启动器](../../orbit/launch.cpp)隔离运行。独立客户端 C/W 自己控制 UI。W 前缀表示能经出口代理访问公网，A/B/C 使用来宾测试站。`WA --scene` 仍是独立的窗口外控件实验。

[Session](../../orbit/session.cpp) 在 `/run/orbit/web.sock` 监听，使用 [Surface](../../orbit/surface.cpp) 的 `AF_UNIX` 和 `SOCK_SEQPACKET` 传递消息。共享缓冲由 `memfd_create` 分配，`sendmsg` 和 `recvmsg` 传递文件描述符，`mmap` 建立映射。Linux 6.18 可从 `net/unix/af_unix.c` 的 `unix_seqpacket_sendmsg`、`unix_seqpacket_recvmsg` 以及 `mm/memfd.c` 的 `SYSCALL_DEFINE2(memfd_create, ...)` 跟踪。这次改动集中在用户态，未修改来宾内核。

## 模型可以怎样设计

用户只需在 WA 说“地址栏放下面，后退和刷新做成左边的两个圆按钮”。模型在授权的 `board.windows` 中取得浏览器内区 `viewport_vu`，已有自定义场景还会提供 `scene`，便于后续询问和局部修改。该摘要保留通过检查的枚举和布局，不含网址、草稿、历史、网页正文或像素。窗口外框、域名与安全提示归系统管理。

下例展示传给 `orbit_layout` 的完整局部场景。坐标相对窗内左上角，`width` 和 `height` 为设计网格。用户拖动窗口无需重新请求模型。缩放时各矩形的同一条边只按一种公式取整，点击和绘制共用投影。

```json
{
  "version": "0.3", "width": 116, "height": 66, "background": "ink",
  "nodes": [
    {"type": "surface", "bind": "tabA.page", "x": 10, "y": 0, "w": 106, "h": 57},
    {"type": "panel", "x": 1, "y": 2, "w": 8, "h": 17,
     "style": {"tone": "ink", "shape": "soft", "variant": "filled"}},
    {"type": "button", "bind": "tabA.back", "x": 2, "y": 3, "w": 6, "h": 6,
     "style": {"tone": "blue", "shape": "round", "variant": "filled"}},
    {"type": "button", "bind": "tabA.reload", "x": 2, "y": 12, "w": 6, "h": 6,
     "style": {"tone": "blue", "shape": "round", "variant": "filled"}},
    {"type": "text_input", "bind": "tabA.address", "x": 10, "y": 58, "w": 105, "h": 7,
     "style": {"shape": "round", "tone": "teal"}}
  ]
}
```

- 保留一个 `tabA.page`。`tabA.address`、`tabA.go`、`tabA.back`、`tabA.forward`、`tabA.reload` 和 `tabA.stop` 按需出现，各绑定最多一次。前往按钮需要地址框，只有地址框时按回车也能提交。按 F6 可从网页回到自定义控件。删除地址框会清掉未提交草稿，保留同一输入框改色或移动时草稿保留。
- `panel` 只做装饰底层，不拦截输入。按钮可用图标或系统提供的文字。可选六种色调、三种外形和实心或描边。暂不支持脚本、自定义动作名、任意网页覆盖层或修改网站 DOM。
- 自定义场景最多 12 个节点，声明上限 4096 字节。绑定矩形不能相交。最小投影尺寸为页面 320×180 像素、控件 32×32、地址框宽 180、文字按钮宽 104。[编译器](../../src/viewport_compile.hpp)按可缩小的视口验证，提示词给出换算后的网格下限。
- A 的预制件示例为 `{"version":"0.3","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"}`。B 继续按旧契约选择普通或紧凑变体。旧版 A 四向声明保留兼容解析。
- 首次打开网站时先校验界面，再申请一次性导航权限。纯布局工具没有导航权限。可修复错误最多改稿三次，仍受同题 120 秒限制。文档变化、窗口交互、撤权、越权和已提交动作都不会自动重放。布局已显示只证明控件已绘制，网页加载另看 `shown_document`。

## 如何复测

Windows 项目根目录运行以下命令。测试使用临时对象盘和本机模拟 HTTPS 服务。

```powershell
.\AIOS.cmd orbit-build all
.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py x86_64 --orbit-ui-only
.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py aarch64 --orbit-ui-only
```

每架构 8 次决策和 16 次后续请求。首轮打开站点时故意提交重叠布局，核对改稿时仍为脱敏目标，再撤去目标并验证零导航。后续测试检查自定义布局、纯样式变化、普通问答、草稿保留、重叠后改稿、越权拒绝、无控件页面和切回预制件。两架构均通过。宿主 `test-scene` 的第二个提供方使用合成数据，只验证几何代码可复用。

`.\AIOS.cmd orbit-test all` 在两种架构的独立临时 C 来宾验证了真实网页渲染、输入、返回、收起恢复、进程隔离与关闭回收。该测试单独覆盖手动客户端。

## 真实模型验收

在独立 x86-64 WA 空白会话中，用 DeepSeek Flash 高强度推理连续修改同一个窗口。下表链接是 1920×1080 虚拟机原始帧。三题的 `actions`、`document` 和 `shown_document` 均为零，测试后已执行 `ai off` 并验证密钥清除。ARM64 使用模拟服务验证，未在 Mac UTM 复测。

| 需求与实机截图 | HTTPS 请求 | 布局尝试 | 提交 |
| --- | ---: | ---: | ---: |
| [左侧蓝色圆按钮和底部地址栏](evidence/34-orbit-buttons.png) | 3 | 1 | 1 |
| [保持位置，只把左边改成青色方按钮](evidence/34-orbit-restyled.png) | 3 | 1 | 1 |
| [隐藏控件，只保留页面](evidence/34-orbit-reading.png) | 4 | 2 | 1 |

第三题第一次布局被拒绝，模型收到反馈后重新提交成功。空白页的历史、刷新等操作处于禁用态，禁用色随主题变化。实际视觉效果由模型决定，例如首题要求深色背景，模型用浅色面板覆盖了大部分底色。通过合法性检查只能证明布局可执行，不能保证每个审美要求都得到满足。
