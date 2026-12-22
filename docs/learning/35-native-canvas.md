# 35　从 Orbit 到原生 Canvas

2026-12-22 · Windows 原生 QEMU · x86-64 和 ARM64

## 先从用户能看到的变化开始

已配置 DeepSeek 的 Windows 日常机正常关机后，双击根目录的 `AIOS.cmd`。在 WA 的空白窗口按 `/` 提问。可以先让网页占满内区，只在左下角放一个圆形后退按钮，再让 AI 改成底部紧凑导航栏，顶部留深色标题带。第一次出现的后退按钮会呈禁用状态，直到存在可以回退的历史。已有网页在改变宽度时可能自己重新排版。

| 接入 | AI 决定的内容 | 应用保留的内容 |
| --- | --- | --- |
| A / WA | 自由安排受权的页面、输入、按钮、图元和单层分组。可直接绑定，可混入预制件，也可只留页面 | 服务定义端口、类型、状态、输入来源与业务后果 |
| B / WB | 选择整套变体或安排多个预绑定组件，加入文字、图元、分组 | 内部绑定不可替换。没有直接绑定和访问草稿的权限 |
| C / W | 不依赖模型。用户可独立手动浏览 | 独立客户端选择私有默认预绑定并调用共享引擎。整窗内容保持私有 |

`W` 前缀表示公网配置，基础 A、B、C 的网页访问仅限来宾内的受控站点。云端模型与网页联网有各自的权限。Windows 运行方式见[启动与构建](33-windows-cross.md)。Mac 的 `WA --scene` 继续使用独立的外置坐标实验和相同的输入与绘制，布局语法仍比普通 WA 窄。

## 当前调用链

```mermaid
flowchart TD
    User["用户请求与最新成功显示的帧"] --> Agent["模型选择目标和动作"]
    Agent -->|"canvas_layout"| Host["原生应用接口 · 当前活动窗口"]
    Agent -->|"orbit_open"| Visit["Orbit · 一次访问意图"]
    Catalog["应用端口与可选 Prefab 目录"] -->|"生成参数和能力说明"| Host
    Host -->|"当前窗口与文档仍匹配"| Compile["Canvas · 编译场景和校验绑定"]
    Visit -->|"首次访问先校验候选 UI"| Compile
    Catalog --> Compile
    Compile -->|"可修复错误 · 无副作用"| Agent
    Compile -->|"合法计划"| Core["Core · 权限和代次复核"]
    Core -->|"绑定或重排"| View["Canvas Instance · 投影、草稿、焦点、命中与绘制"]
    Local["C / W 客户端 · 私有目录"] -->|"本地展开"| View
    View -->|"真实用户手势"| Service["浏览服务 · 文档、动作序号、历史"]
    Core -->|"单独的一次导航授权"| Service
    Service -->|"状态与页面表面"| View
    View --> Frame["系统可信窗框和显示合成"]
    Frame -->|"授权的公开场景与条件显隐"| Agent
```

- [Orbit 端口目录](../../orbit/controls.cpp)发布一个页表面、地址编辑和导航动作。页面由隔离的 WPE WebKit 进程渲染。应用向 Canvas 提交状态、控件语义和业务回调。网页没有发布系统能力的入口。
- [应用接口](../../src/native_provider.hpp)和[适配器](../../orbit/bridge.cpp)负责发现、冻结目标以及分别申请绑定和访问。`canvas_layout` 是当前应用内区的通用工具，白板对象树仍通过 `canvas_apply` 更新。`orbit_open` 单独处理站点访问。首次访问要求非空界面，遗漏时可在原目标内重试。导航授权不会随重排复用。
- [绑定编译器](../../src/native_binding.cpp)从同一目录生成工具描述并校验模型输出。作用域、输入来源和端口类型取自本地目录。替换前先编译新计划。已知组件形状错误会给出修正机会。当可修复的布局出现冲突，`diagnostic.at` 和 `conflicts_with` 定位到从零开始的节点下标，附加两个投影前的网格矩形。控件过小时 `minimum_wh` 返回在当前网格下可接受的最小尺寸。未知组件、越权事件和失效会话不能借重试获取权限。每轮最多四次布局尝试，成功后释放写工具。
- [Canvas 实例](../../src/native_instance.hpp)管理帧、草稿与条件。一个输入端口换位置、样式或临时隐藏时保留草稿，真正解绑时清空。更换目录或授权代次后旧计划不能处理输入。禁止用重排触发前往或提交。编辑中的按键、滚轮和正常业务状态更新不逐个发给模型。
- [绘制](../../src/native_paint.cpp)、[输入](../../src/native_input.cpp)和[可信窗框](../../src/native_frame.hpp)使用同一投影。先画装饰，再画表面，最后画控件。反序命中跳过装饰，圆角的透明区域让事件穿过。文字与局部背景对比度不足时使用高对比前景。域名、安全提示、关闭确认等由系统保留。
- [上下文](../../src/conversation_context.cpp)把最新的视口、已提交的公开声明和显示状态提供给模型。`controls_displayed` 说明整帧已显示。`visibility` 仅返回公开声明引用的条件及其真假。内置预制件的私有条件、网页、手动输入和凭据不加入该投影。上下文可以包含模型自己写入的装饰文字。
- [图库和计数器测试](../../tools/test-native-binding.cpp)不链接 Orbit。在同一实例组合两个测试来源，验证输入、绘制、条件显隐和来源隔离。相同的控件名不能跨授权代次继承草稿。

## 一次混合布局的输入

以下是 `canvas_layout` 的完整参数。根网格 116 × 66 代表本例的窗内区域。实际请求应参考 `viewport_vu` 和当轮最小尺寸提示。坐标和尺寸是整数，分组内使用局部坐标。在另一个分辨率上 Canvas 会重新投影。

```json
{
  "version": "0.3",
  "width": 116,
  "height": 66,
  "nodes": [
    {"type":"surface","bind":"tabA.page","x":0,"y":0,"w":116,"h":57},
    {"type":"prefab","ref":"app/orbit/AddressField@1.0.0","variant":"compact","x":0,"y":57,"w":116,"h":9},
    {"type":"button","bind":"tabA.back","x":3,"y":46,"w":8,"h":8,"overlay":true,
     "style":{"tone":"blue","shape":"round","variant":"filled"}},
    {"type":"button","bind":"tabA.reload","x":105,"y":46,"w":8,"h":8,"overlay":true,"visible_when":"idle"},
    {"type":"button","bind":"tabA.stop","x":105,"y":46,"w":8,"h":8,"overlay":true,"visible_when":"busy"}
  ]
}
```

`tabA.address` 可以直接绑定输入框，`tabA.go` 固定从该输入框提交。还可以绑定 `tabA.forward`。使用 `visible_when` 时可选 `idle`、`busy`、`canBack`、`canForward`。只有互斥条件的控件可以共用同一区域。允许显式浮在表面上的输入或按钮。装饰可选 `panel`、`line`、`ellipse`、`text`。一层 `group` 可包含子节点。共计最多 12 个节点，声明最多 4096 字节，装饰文本最多 48 个 UTF-8 字节。当前提供六种色调、三种形状、填充或描边及图标或标签。禁止执行模型脚本。

B/WB 可以将页面换成 `{"type":"prefab","ref":"app/orbit/Page@1.0.0","x":0,"y":0,"w":116,"h":57}`，只保留地址栏预制件并移除直接绑定。也可将地址栏替换为 `app/orbit/NavigationBar@1.0.0`。完整预设使用 `{"version":"0.3","ref":"app/orbit/NavigationBar@1.0.0","variant":"normal"}` 或紧凑变体 `compact`。完整预设自带页面，嵌入导航栏时要另放页面。旧 B 的三字段预绑定声明仍可读。旧 A 的无版本四向导航栏声明已经移除。

## 验收记录

Windows 原生 QEMU 上的 x86-64 和 ARM64 均通过下列项目。

- 使用模拟 HTTPS 检查 A 的初次漏交 UI、候选框相交、同目标自动改稿、撤销访问、局部改色、输入草稿、纯页面、图元与悬浮命中区。读取的显隐状态区分 `idle=true` 和 `canBack=false`。B 的内嵌预制组合、拒绝自行绑定、拒绝借布局导航和恢复整套变体均已通过。
- C 私有窗口以真实 WPE 访问隔离站点。验证了链接、键盘、滚轮、后退、收起恢复、关闭和全新会话。进程回收后剩余数、RSS 与文件描述符数均为零。媒体测试验证 H.264 动画、暂停、继续和 AAC 解码后的 440 Hz 虚拟音轨，不涉及真实扬声器。
- W 通过真实公网 HTTPS 访问 example.org 和 www.kernel.org，验证了网页像素、拒绝回环地址、关闭后重开。该测试不加载模型凭据。WA 和 WB 在无模型时保持未绑定，未自行访问网站。
- 基础版通过启动、协议、对象盘和 DHCP 回归。宿主测试覆盖受权目录、输入与像素、外置控件及独立应用组合。

### x86-64 空白临时机的 DeepSeek 实测

以下图片是来宾帧缓冲截图。第一组两次 WA 和两次 WB 均在首次调用 `canvas_layout` 时提交成功。所有回合保持 `actions=0`、`document=0`、`shown_document=0`。关闭测试机前已核对 `cloud=off key=missing`。ARM64 使用模拟服务回归，未在 Mac UTM 实机重验。

| 提问要点 | 实际来宾帧 |
| --- | --- |
| WA 让页面铺满，在左下角悬浮蓝色圆形后退按钮 | [检查按钮和空白页](evidence/35-floating.png) |
| WA 改为底部紧凑导航，顶部增加深色标题带、文字和青色圆点 | [检查标题对比度和复用的导航栏](evidence/35-composed.png) |
| WB 把导航预制件移至页面下方并添加青色分隔线 | [检查两个独立预制件的位置](evidence/35-prebound.png) |
| WB 恢复标准完整预设 | [检查顶部导航和页面](evidence/35-normal.png) |

### 地址栏预制件和独立按钮混排

首次追加复杂请求时，旧回执只报告拒绝类别。真实模型的两次候选未提交，随后收尾出现 `tool_markup`。没有记录候选原文，无法反推具体的非法字段。现在目录明确列出预制件已经占用的公开端口、互斥条件以及是否可浮在表面上，拒绝回执提供出错位置。两架构的模拟回归都核对了冲突节点和矩形。宿主还验证了加载状态在鼠标按下和松开之间改变时，不会误发停止命令。

以下两句在新镜像同一台临时 WA 上依次通过。均为一次决策、一次工具提交、一次模型收尾，首次提交成功，无导航。空白页没有历史和文档，按钮显示禁用标记。真实截图说明可见效果，动态切换由状态注入测试验证。

1. `Orbit: compact AddressField prefab at bottom. Float a small teal round Back over page at lower left. At lower right float blue round Reload when idle and Stop at same position when busy. No site.`
2. `Move the address prefab to the top and change the floating Back button to rose. Keep the other controls and conditions as they are, without opening any website.`

| [底部地址栏和独立按钮](evidence/35-mixed-before.png) | [移动地址栏并单独改色](evidence/35-mixed-after.png) |
| --- | --- |
| ![移动前](evidence/35-mixed-before.png) | ![移动后](evidence/35-mixed-after.png) |

## 复验与边界

```powershell
.\AIOS.cmd orbit-build all
.\AIOS.cmd orbit-test all
.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --orbit-ui-only
.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --prefab-only
```

在 `ai orbit status` 中，纯重排应改变 `layout` 或已显示的场景。`actions`、`document`、`shown_document` 应维持原值。输入球和 `ask` 单次提问上限是 256 个 UTF-8 字节。若未提交，检查 `ai status` 的 `feedback_rounds`，再检查控制台里的拒绝短码。按 `Ctrl L` 需要场景包含地址框。只有网页时可通过输入球要求恢复导航预制件。

当前来宾只有一个活动的原生应用提供方。独立宿主用例没有验证来宾中的第三方安装、多服务权限协商和跨进程订阅。多服务复用同名表面前仍需给迟到的帧附带可信来源与代次。普通白板协议和应用内区仍各有提交入口。这里记录的是可运行的 0.3 子集。完整目标见[原生 App 设计](../application-framework.md)和[A 模式设计](../canvas-a-refactor.md)。
