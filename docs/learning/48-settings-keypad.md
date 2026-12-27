# 48 · 卡片、按键计算器与系统设置

从 [系统应用与 Core 能力全集](../capabilities.md) 查注册名，从[本机服务](../local-services.md)查对象语义。本记录把模型是否选对工具、Core 有没有实际写入、来宾最终显示什么分开核对。截图来自 Windows 原生 QEMU 的独立临时来宾，使用空白测试盘。未向模型发送日常对象、网站或截图。

## 先试这三件事

正常关机后用相同入口启动新镜像。已配置 DeepSeek 的 Windows 日常入口为 `AIOS.cmd`。有数据的旧卡片仍会按已保存的定义恢复。

| 操作 | 期望结果 |
| --- | --- |
| 点顶栏“设置”或按 `F6` | 打开常规设置卡片，再按一次收起。离线也能操作 |
| 输入 `打开黑暗模式` 或 `我想要打开wifi` | 分别出现一行真实开关、两行网络状态。显示开关时原值不变，点开关才生效 |
| 输入 `give me a button type of calculator` | AI 自行设计按键与显示区。试按 `7 × 6 =`，再按 `+ 8 =`。关闭模型也能计算 |

悬停或选中 WebView 卡片后，顶部中间的小横柄可以拖动。右上角保留关闭和可选的最大化、还原。支持缩放的卡片还有右下角拖柄。关卡片保留已保存的对象。清除算式用计算器的清空键。永久删除另行确认。

## 计算器为什么只有输入框

在修改前的 x86-64 WA 临时机上使用原句，首次候选收到 `web_issues=invalid_editor`。最终模型显示了[只有算式输入框的计算器](evidence/48-calculator-before.png)，没有可点的数字。这次实测能确定旧协议的限制和该次拒绝码，无法从拒绝码还原此前每一次模型输出。

当时计算服务支持一次性 `system_calculate`，也支持 `calculator.set` 替换整条表达式。WebView 可以展示结果和编辑表达式，按钮只能绑定已登记动作。缺少“给某个计算器按一个键”的业务操作，模型也不能给卡片塞脚本自行维护算式。因此仅增加一段提示语或画一组按钮无法补齐交互。

### 现在一次按键怎么走

1. [模型目录](../../src/web_card_tools.hpp)提供 `calculator.press` 和允许的键。AI 决定按钮样式、标签、顺序和布局，用 `data-action`、`data-target`、`data-key` 声明按键。没有内置计算器整卡。
2. [标记检查](../../orbit/widget-markup.hpp)将 `×` 等别名规范化。[受信绑定编译](../../src/service_bindings.hpp)核对动作、目标、键三者一致，且同卡有相应的表达式或结果读数。错误键和不存在的字段都不能提交。
3. [卡片宿主](../../orbit/card_services.cpp)匹配本地输入和当前文档的授权，经 `system.objects` 发起带修订的 `action`。[Core](../../src/service_records.hpp)在同一事务中用[计算器](../../src/calculator.hpp)维护表达式、结果和等号状态。卡片不能提交计算结果。
4. Core 将更新后的状态投影回窗口。键盘输入不访问模型。重排或重启不会重放按键。按等号后输入数字开始下一道算式，输入运算符可以接着用上次的结果。

在 x86-64 WA 上重复两次相同原句，模型均首次提交成功。下面这次由 DeepSeek 生成布局，随后 `ai off`，在来宾里通过 QEMU 鼠标点击。四次点击后修订由 1 到 5，表达式和结果都为 42。再点三次到修订 8，[读数为 50](evidence/48-calculator-50.png)。

![真实模型生成的按键计算器，断开云端后点出 42](evidence/48-calculator-42.png)

## 改造界面时能不能保留之前的结果

x86-64 WA 镜像 `e2c510bcb063` 的独立来宾中，输入“请给我画一个有数字和运算按键的计算器”。第一批就通过，模型选择了五列布局。手动按完 `7 × 6 =` 后询问“把这张计算器的数字按键改成蓝色，保持按键位置和已有计算结果”。这一轮曾出现 `tool_markup`，会话自动续接一次，最终只提交了一次卡片编辑，`web_display=verified`。视图修订从 1 到 2，业务修订保持在 5，读数仍为 42。

再让 AI “把显示网格点和减弱动态效果放到同一张设置卡片里”，随后“只关闭设置卡片”。两轮各调用一次工具，均核验通过。断开云端后继续点击 `+ 8 =` [算到 50](evidence/48-edit-offline.png)，业务修订到 8。已核对 `cloud=off key=missing` 并关闭临时来宾。

![真实模型改配色后的计算器保留 42，下面是两项组合的设置卡](evidence/48-edit-settings.png)

## 卡片四角和标题栏

顶部的白条来自合成器先留出的 3 VU 外框。即使网页首行画满颜色，也无法覆盖这段区域。现在 [WebView 视口](../../src/web_card.hpp) 从外框顶部开始，`bar_vu=0`。模型和受信布局使用同一套尺寸。卡片标题仍是识别、查找和重开的元数据，卡片内部是否有标题由它自己决定。

[卡片合成器](../../orbit/cards-host.hpp)在画完内容和悬浮控件后，按[统一圆角遮罩](../../src/card_frame.hpp)还原四个角外的底图，边缘留抗锯齿。对加载中、重排预览和回滚保留帧使用同一边界。命中也排除角外像素。模型收到 `controls_overlay_vu`，可把内容放满，避免把关键按钮放到悬浮操作区。

[对象库迁移](../../src/service_schema.hpp)把旧版已存外框高度减去旧标题栏高度，保留内容高度、左上角和最大化状态。数据库更新到 `user_version=4`，下次启动不会重复扣减。旧 HTML/CSS 的自设内边距、标题和配色保留。Orbit 的站点来源与窗口管理仍由应用外框承载。

## 一套设置，两种入口

[顶栏和键盘](../../src/protocol_main.cpp)与 [MCP 工具](../../src/settings_tools.hpp)使用同一[原生设置视图](../../src/settings_paint.hpp)。用户打开全量面板，AI 也可以只选需要的项目或组合几行。网络行只读，模型工具只读状态或管理视图。选择 `wifi` 时会带来宾网络连接状态。

- 系统开关来自 [设置目录](../../src/system_settings.hpp)。在同一开关按下和释放，或从本地键盘激活后，[PersonalClient](../../src/personal_client.cpp)提交一个明确的值和预期修订。Core 的 `system.settings` 按所有者保存偏好。离开按钮后松开、过期修订、模型附带的 `value`、改写硬件状态均不生效。
- 深色模式更新系统外观。声明主题变量的卡片收到新的颜色，无需重建 WebView。固定色卡片、网页和媒体保留原样。显示网格开关不改变吸附，减弱动态效果由白板合成器处理。
- 当前 QEMU 暴露虚拟以太网。Core 读来宾的网卡类型、链路和地址，无线设备存在与网络连接分别判断。没有无线网卡时不显示虚假的开关。连接状态只反映来宾链路，不做互联网连通性承诺。没有新增无线扫描、选择热点、输入密码或修改宿主网络的能力。

x86-64 WA 实测依次输入 `打开黑暗模式`、`我想要打开wifi`、`打开系统设置`、`关闭设置卡片`。四轮均一次调用，`settings_display=verified`。第一轮只出现[单行开关](evidence/48-appearance.png)，用户点击后才切到深色。第二轮的[网络小卡片](evidence/48-network.png)同时显示“未检测到无线网卡”和“已连接”。整个过程没有触发 Orbit 导航。实测结束确认 `cloud=off key=missing` 并关闭临时来宾。

在 x86-64 临时机中，用 QEMU 的 `set_link` 切断再恢复虚拟网线。设置卡片从[已连接](evidence/48-network-up.png)变成[未连接](evidence/48-network-down.png)再恢复。两次变化都只由来宾轮询触发，Wi-Fi 行的像素始终一致。旁边两张测试卡分别使用主题变量和固定橙色，能直接比较配色。没有更改 Windows 宿主的网络设备。

![完整设置卡片和深色系统控件](evidence/48-full.png)

## ARM64 上同屏核对

在 ARM64 WA 镜像 `09d508c89f3e` 上，用同一句英文重新生成。DeepSeek 自行选择了四列布局，第一批即通过，`mcp_calls=1`、`first_apply=committed`、`web_display=verified`。随后依次打开深色模式、[无线网络](evidence/48-arm-wifi.png)、完整设置、关闭设置。四轮都只调用一次设置工具并核验显示。原卡片仍在 `[122,6,34,46]`，业务修订始终为 1，空白 Orbit 没有产生导航。

断开推理后，在来宾中点 `7 × 6 =` 得到 [42](evidence/48-arm-keypad.png)，再点 `+ 8 =` 得到 50。按 `F6`、空格、`F6` 切换主题并收起设置，计算器和系统外观一起变色。两组操作后修订分别为 5 和 8，主题切换没有多写一次记录。退出前确认 `cloud=off key=missing`。

![ARM64 来宾在断开推理后显示 50，同一按键计算器跟随深色模式](evidence/48-arm-dark.png)

[模型请求中的 8 份函数说明与 JSON Schema](evidence/48-tools.json)摘自 x86-64 WA 模拟服务首次请求，含两个设置工具和六个本机业务工具。样例没有打开的 WebView 卡片、对象值、会话标识或用户消息。它只说明这一帧的参数形状，完整工具列表以[能力全集](../capabilities.md)为准。另用临时机检查单次存储授权、创建 WebView 和检查原生画布三个阶段，收集[全部 22 个函数的参数样例](../capabilities.tools.json)。x86-64 和 ARM64 各自导出并将临时视图引用替换为角色名，两份文件字节一致。

## 输入和系统调用

本轮沿用 [Windows 双架构的 Linux 6.18.69-0-virt](33-windows-cross.md) 与 evdev 输入链路，没有修改内核。来宾的 `drivers/input/evdev.c` 中 `evdev_read` 把按键、指针和按钮事件交给 [display.cpp](../../src/display.cpp)。[协议主循环](../../src/protocol_main.cpp)先检查最后一帧的命中，再区分系统开关和卡片操作。服务通过本地套接字提交，SQLite 位于来宾对象盘。最终显示走现有帧缓冲路径。

网络探测在 [Core 的 probeNetwork](../../src/personal_store.cpp) 中执行，`getifaddrs` 枚举来宾接口，`stat` 检查 `/sys/class/net/<接口>/wireless` 或 `phy80211`。运行时只返回是否探测成功和两个布尔值。可以先比较设置卡片和来宾内的接口状态，再排查虚拟机网络参数。Windows 宿主的 WLAN 开关不参与判断。

## 回归与排查

| 检查入口 | 实际检查 |
| --- | --- |
| `.\AIOS.cmd test-capabilities` | [登记检查](../../tools/check-capabilities.py)、[反例](../../tools/test-capability-guide.py)，包含漏记、过期索引、键表不一致 |
| `.\AIOS.cmd test all`、`.\AIOS.cmd test-shared all` | 基础镜像引导、网络、Core、原生画布和共享 C++ 程序 |
| `.\AIOS.cmd orbit-test all` | A、B、C 离线浏览器、会话、沙箱和手动输入 |
| `.\AIOS.cmd test-cards all` | [Core 与迁移](../../tools/test-services.hpp)、[绑定](../../tools/test-web-card.cpp)、[MCP Schema](../../tools/test-capabilities.cpp)和十卡隔离 |
| `.\AIOS.cmd test-projection all` | 注入卡片通道、读取、停滞、重新授权和重连五种故障，核对其他卡片不重启、数据不重复写和真实像素恢复 |
| `.\AIOS.cmd test-mcp all` | [来宾工具参数核对](../../tools/cross/capability_probe.py)、当前目录、窗口外框、拖动、关闭、WebView 定义和已有对象恢复 |
| `.\AIOS.cmd test-services all --mode all` | [计算器](../../tools/cross/keypad_test.py)错误键和目标整批回滚、快速连按、样式重排、重启输入、结果像素。[设置](../../tools/cross/settings_test.py)检查状态、拒绝模型写值、显示与实际命中、颜色、重启和离线操作 |
| `.\.cache\win\python\python.exe -B -X utf8 tools\cross\workspace_test.py x86_64 --mode A --resolution 2560x1440 --pictures` | Orbit 铺满时仍可用顶栏设置，按空格切换深色和浅色，`F6` 收起后检查外框不动、没有额外导航。ARM64 改用 `aarch64 --mode B --resolution 1600x900` |
| `.\.cache\win\python\python.exe -B -X utf8 tools\cross\service_ports_test.py all --mode all --reboot` | 逐个验证结构化属性、实际可编辑项与离线重启 |

上述回归默认使用临时盘和模拟服务。真实模型结果单独记录。调试时先看 `ai status` 的 `web_issues`、`settings_issues` 和 `settings_display`，再核对实际卡片、对象修订、显示和输入。不要把一次模型回复当作写入结果。首轮复现镜像指纹 `20c3132896b9`，按键实测 `4f80e2823aea`，设置实测 `4fa57bde935a`，均为本轮 x86-64 WA 的阶段构建。

## 本轮验证结果

本机用 Windows 原生工具链和 QEMU。`.\AIOS.cmd build all` 生成基础版 x86-64 `579cc2c3b416`、ARM64 `92f1b7ea84c6`。`.\AIOS.cmd orbit-build all` 生成 Orbit 版 x86-64 `e2c510bcb063`、ARM64 `09d508c89f3e`。这里记录的是镜像清单摘要前 12 位。

- 两个目标均通过基础版启动、协议、共享 C++ 测试、Orbit A/B/C 离线交互及十卡隔离。十张 WebView 各点四轮，40 次全部更新。暂停其中一张的脚本 12 秒，其他九张的 36 次点击也全部更新。
- MCP 和系统服务覆盖 WA、WB，含本轮阶段镜像 `d26c307af0df`、`54dc40628768` 上的回归。两种架构还分别验证了无 WebKit 基础版、本地服务端口、旧库升级和重启。两种最终 Orbit 镜像各跑过五种故障恢复。WA 和 WB 均通过按键交互、设置项实际点击、网络中断与恢复、无模型重启和固定色卡片测试。
- x86-64 A 在 2560 × 1440、ARM64 B 在 1600 × 900 下最大化 Orbit，打开完整设置、切换深浅色再收起。浏览器一直保持铺满，未误触导航。
- Windows 侧通过 40 项 Python 测试和 9 项能力清单检查。完整的 MCP 套件与新加的参数比对分别跑过，服务端口遍历也单独跑过。后续的 `test-mcp` 和 `test-services` 入口已分别包含这些检查。
- 此次没有运行 macOS UTM，也没有接入实体无线网卡。虚拟场景只证明来宾内的设备判断、链路显示和控件行为。
