# AIOS v0.0.6 · 研发交接

基线来自 GitHub 的 1acbb61 和 965d3f4。前者带入系统代码、学习记录与 Mac 开发流程，后者涉及运行凭据。Windows 分支新增双架构开发包。下方的 Mac 结果来自仓库记录，Windows 结果来自本机虚拟机。

## 最终希望用户能做什么

用户说“新版相机预览为什么慢”，系统可以先用一句话回答，也可以在当前工作面旁画出采集、处理、等待三段时间，允许用户拖动等待时间观察假设结果。追问时能指向当前图里的对象。需要用户确认的业务操作必须另行授权。此例的 0.1 工作台只演示固定数值和本地规则，不能当成当前相机测量或模型推理的证据。

这体现了[愿景](vision.md)中的主线。AIOS 是基于 Linux 的轻量操作系统，AI 协助理解和选择表达，用户可随时中止、修改或收起。界面按逻辑单位 VU 布局。精确文字、照片、视频和命中仍按内容与显示设备的精度处理。视图能消失，原始对象可以继续存在。

| 概念 | 数据或责任 | 以消息为例 |
| --- | --- | --- |
| Object | 业务对象身份、数据、修订 | 某条消息，按授权读取 |
| Capability | 核验调用方后允许的操作 | 查询会话或提交草稿 |
| Prefab | 可复用的结构、插槽和事件声明 | 消息气泡的定义，保存时剥离私有值和授权 |
| View | 当次场景里的实例和交互状态 | 当前展开的气泡，关闭不会删消息 |

消息例子说明设计语义，真实 Bubble 收发仍在[方案阶段](canvas-protocol-0.3-bubble.md)。

## 从问题到像素，再到业务结果

1. 设备事件走 [display.cpp](../src/display.cpp) 和 [protocol_main.cpp](../src/protocol_main.cpp)。串口问题从 [shell.cpp](../src/shell.cpp) 进入 [Questions](../src/canvas_questions.hpp)。两条路径都到 Conversation。时间查询可以走 [askLocal](../src/protocol_scenes.cpp)。
2. 获准的云端请求由 [conversation.cpp](../src/conversation.cpp) 准备上下文，经 [IInferenceBackend](../src/inference.hpp) 发出。模型可提出发现、检查和提交请求。授权共享、一次性分享、工具权限与执行权限需要分别核对。当前会话上下文不能当成长期记忆。
3. [ai_tools.cpp](../src/ai_tools.cpp) 和 [protocol.cpp](../src/protocol.cpp) 核对参数、版本、场景修订及布局约束。[protocol_ui.cpp](../src/protocol_ui.cpp) 和 [raster.cpp](../src/raster.cpp) 生成像素。检查提交回执后，还要看写帧、命中及 [result_verification.hpp](../src/result_verification.hpp) 的结果。普通交互和绑定在本地执行。
4. 涉及真实读写时沿 Unix socket 到 [server.cpp](../src/server.cpp)，核实对端身份，再由 [Core](../src/core.cpp) 检查能力。对象由 [store.cpp](../src/store.cpp) 持久化。跟踪一次 put 时对照请求号、事件号、修订号与冷启动后的 get。画布已显示、业务动作已受理、对端已收到是三种不同事实。

## 进展及下一步

[v0.0.7 计划](web-cards.md)已在 Windows 双架构临时机验证 [P0 统一显示与十卡白板](learning/42-surface-cards.md)和 [P1 动态卡片与首批绑定](learning/43-ai-web-cards.md)。日常 AI 入口可创建、检查、编辑和批量安排卡片。`.\AIOS.cmd run-cards` 仍只运行 P0 固定文档。下一步做 [Orbit 控件与网页分离](orbit.md#混合卡片验证)。[底部程序坞](dock.md)和统一窗口管理已进入开发镜像。[原版微信和 GTK](learning/50-linux-apps.md)已在两种 Windows QEMU 实验来宾里通过 Wayland 运行。[联网版](learning/51-linux-online.md)为微信单独提供网络和持久资料盘。Linux 程序无需适配 AI 框架。真实账户和桌面服务另行验收。

| 范围 | 有证据的进展 | 仍需验证 |
| --- | --- | --- |
| 系统与 Core | Mac 自编内核、Buildroot、BusyBox、进程降权、对象盘。Windows 已在两种架构验证图形启动、身份、读写、冷启动及 GDB | 实体板卡、板级驱动以及新内核配置的长期回归 |
| 云端与画布 | Mac 有真实 DeepSeek 和模拟 HTTPS 记录。0.2 已实现通用图元、控件、受限事件、用户模板、布局和结果核验 | 真实数据的稳定订阅、跨应用重绑、长期记忆、语音和本地模型 |
| Orbit | Mac 的 WPE 单标签、手动整窗 C、预绑定 B、受限导航 A，另有外置独立控件和媒体实验 | 通用 A、多个提供方、任意图元树、可靠的业务回传。Windows 发行包暂不含 WPE |

近期建议从 [A1 目录与类型检查](canvas-a-refactor.md) 开始。在 Windows 先用两个提供方做离线编译，缺端口、越权、循环依赖和冲突时都保留原场景。再推进表面与焦点、Core 权限和结果投影。把同一提交送到 Mac 的独立回归环境，验证真实网页和外置控件。重排前后应核对 actions、document、shown_document 和内容像素，防止重复导航。保留 B、C 回归和日常机的对象盘。

[路线与验收](roadmap.md) · [Mac 日常启动](learning/32-daily-aios.md) · [Windows 构建和调试](learning/33-windows-cross.md) · [实测进度](progress.md)
