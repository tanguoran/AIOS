# Canvas Protocol 0.2 · v0.0.6 运行契约

**诊断提示。** 当前 `last_outcome=done` 表示会话正常收尾。若 `last_commits=0` 且 `last_apply=suppressed`，本题没有提交新画面。显示修订和场景修订相同也可能对应旧画面。请结合目标视图与实际画面判断。详见[东京案例和后续设计](canvas-planning.md#东京案例推演)。自适应会话新增的判据见下节。

本页只列首版来宾已接受的请求。更多设计见[完整协议](canvas-protocol-0.2.md)，运行记录见[进度](progress.md)。宿主独立的 `protocol-cli` 保留 0.1，本文 JSON 面向 [AI 工具适配器](../src/ai_tools.cpp)。

## 三个入口

1. `canvas_discover({})` 返回版本、工作区、类型、图元、颜色、时间源、公开预制件及限额。特性名为 `graphics`、`controls`、`bindings`、`local_events`、`prefab` 和 `transient_defs`。
2. `canvas_inspect({})` 返回场景、视口和目录修订，画布是否允许绘制、占用范围及可见的公开节点。画区给出标记数，预制件实例只公开引用和边界。受限的第一串口检查如果返回 `truncated`，不要将省略的节点当作空场景。 第一串口在公开结果超过 1000 字节时改报 `public_types` 和合计 `mark_count`，省略节点与占用明细。
3. `canvas_apply` 接受下例中的完整对象。将 `scene_rev` 用作 `base_rev`，另两项修订原样带回。可选 `requires` 列出必需特性。0.2 请求必须含 `catalog_rev`，不接受 `preset`。联网自适应会话的工具目录、发现结果和提交入口均关闭旧卡片。下文兼容示例用于了解底层事务。

[真实 DeepSeek 试验](learning/21-deepseek-live.md)记录了从中文提问到来宾点击的完整过程。一次成功提交只保证该批操作有效。同一问答中后续请求失败时，先前提交的内容仍可见。

## 自适应会话

`ai status` 的 `visuals=adaptive` 表示此版本具备主动呈现策略。模型可按任务选择仅回答。仅文字指令、关闭或暂停时隐藏绘图工具。自适应绘图须先检查画布，模型不能用参数要求扩大预算。每题可提交一批新根。可按本次显示帧跨任务更新原生 AI 视图，`recent_root` 只是可写时的提示。

- **授权。** 每次生成重新组装 `aios.context/0.1`。普通问答默认带上白板窗口摘要，K 可按单题或任务授权额外布局，G 可预览与撤销。显式工具调用、普通问答历史与摘要分开控制。撤销共享后停用画布工具。仅文字请求没有布局或视图工具。详细范围见[学习记录 25](learning/25-context-planning.md)。
- **检查与发现。** 相较第一串口的本地检查，发给模型的检查回执过滤占用信息，只公开允许编辑的节点并用当题数字别名。`canvas_apply` 不能使用串口的真实 ID 或摘要中的字符串引用。获准的自适应检查会提供成对的连续尺寸选项及剩余预算。发现列出 `content_fit`、`local_proof`、`series`、`batch_create` 与布局度量。
- **批量新建。** 多个新根共用一个 `ops` 数组，每项为顶层 `create`。同一响应中并列的多个 `canvas_apply` 也可合并，要求全为顶层新建、事务头一致、合并后符合单次参数与布局预算。依次为每个新根预留位置，不挪动已有视图。整批试绘后发布一次，回执含 `created_roots`。任一项未通过，整批保持零提交。可以整组撤销新建。
- **关闭窗口。** `canvas_dismiss` 在精确匹配或批量关闭时要求提交完整集合。按单个窗口的描述选择时只能传入一个候选引用，禁止空参数和并行调用。关闭与绘图使用独立的引用和权限。详见[上下文与显示核验](context-engine.md#位置与分工)。
- **原地编辑。** 可以用一批 `patch` 更新多个窗口。手动摆放的视图允许修改公开文字、文字样式和图形标记，保留根的位置和尺寸、交互绑定和走时来源。固定、隐藏、过期或私有实现不可编辑。文字变长时可在固定宽度的自适应列内使用原有空位重试，仍然放不下则拒绝。对同一字段的冲突并行修改整批拒绝。
- **位置建议。** `canvas_apply` 可选 `placement` 为当前选项的 `ref`，`relation` 取 `nearby`、`compare`、`steps` 或 `independent`。选项不保留空间，不授予移动权限。手动摆放的目标不参与自动重排。
- **布局。** 默认 `fit` 先测量后定位。工作区随显示比例扩展，采用 3 VU 网格，根之间保留 2 VU。单根按基准 160 × 94 VU 的宽 45%、高 60%、面积 22% 计算。宽高上限取整到完整网格，面积独立向下取整，上限为 72 × 57 VU 和 3308 平方 VU，三项要同时满足。辅助内容合计至多三分之一，直接响应当前任务时至多一半，扣除保留区。优先不动旧视图，再考虑一个同任务辅助根合计 12 VU 内的移动。跨任务等调整需 G 确认，最多移动两个根，确认前旧场景继续生效。手动摆放、固定、键盘焦点与输入中的视图受保护。精确模式保留协议边界与试绘检查。候选至多试绘两次，普通静态文字可小幅避让，动态绑定与精确坐标不参与该平移。
- **结果。** `ai status` 用 `presentation`、`evidence`、`matched`、`commit_rev`、`frame_rev`、`frame_serial` 区分已显示、复用、局部完成、证据不足、目标失效与未提交。单次显示不能证明业务已执行或地理位置准确。若为 `approval_required`，原请求保持零提交。用户后来确认的独立结果追加为 `layout_result` 与 `layout_rev`，不改写原请求计数。
- **字形。** 自适应布局按图集测宽，正文 2 VU，普通标题 2.55 VU。`result` 在 3 VU 字号下排宽不超过 24 VU 时保留该字号，更长的结论使用 2.2 VU 粗体。数字跟随短拉丁单位时，整组能在新行放下就一起换行。字形的实际像素宽度、行数和点击区域由来宾决定。
- **数量关系。** 可选顶层 `series` 声明 `axis` 为 `w` 或 `h`、非空 `unit`、2 至 128 个不重复的公开矩形 `keys` 及等长正数 `values`，可带 `total`。只针对一个变化的根，核查长度与数值比例（容差取 0.125 VU 和长度的 2% 中较大者），以及所声明的合计。未声明时没有这项数值保证。
- **回执。** `quality=proof_passed` 附首个变更根的 `bounds` 及从零开始的 `layout_pass`。质量拒绝返回 `quality_check`、短问题码及修改建议，最多给一次质量修正机会。空间不足可以 `suppressed`。语法和版本错误另行处理。按每次事务提交，后续失败不会撤销之前成功的批次。 新根发布或绘制明确终止后，后续请求仅用于简短回答。动手观察效果的提问会要求至少一次模拟中的控件外像素发生变化，否则报告 `missing_effect`。这是效果检查，无法证明业务或图像语义正确。 这类问题的自适应候选还会检查测试状态下主体跨度，排除装饰、标题与控件后仍小于 3 VU 的占位图会收到 `missing_subject`。
- **本地观察。** 第一串口 `inspect` 增加 `adaptive_views`、`display_ready`、`display_revision`、`display_input`。大场景摘要最多保留三个根的 `root_bounds`。获准摘要可以包含写帧就绪与修订，原始输入和完整帧记录留在来宾。写帧成功只说明来宾写入完成，仍需在 UTM 查看画面和操作反馈。

只有启动参数显式选择 `aios.canvas_policy=compat` 才使用兼容会话，并报告 `visuals=compat`。旧版模拟 Cloud 和固定尺寸 0.2 回归使用这一模式。模型不能在运行时切换。实机主动绘制验收必须核对 `visuals=adaptive`。

重复已验证的同一问题，若实例可见、场景和交互代次未变、未要求新建或编辑，可走本地核验。成功时为 `presentation=reused`，当题请求、调用和提交均为零。该路径仍消费当题授权，不能当作新测量。自适应会话拒绝本次请求没有公布的工具，在执行批内首项前检查整批名称。

## 最小请求

在初始空画布放置蓝点和按钮。窗口拥有布尔状态，按钮切换它，画区从同一变量读取可见性。点的中心使用小数 VU。没有模型参与点击后的更新。

```json
{
  "base_rev": 0, "viewport_rev": 1, "catalog_rev": 1,
  "ops": [{
    "kind": "create",
    "node": {
      "type": "window", "name": "sample", "x": 8, "y": 15, "w": 32, "h": 22,
      "state": {"on": true},
      "children": [
        {
          "type": "graphic", "x": 2, "y": 2, "w": 28, "h": 9,
          "marks": [{"type": "point", "key": "dot", "x": 14, "y": 4.5, "r": 2, "fill": "blue"}],
          "bindings": {"mark/dot/visible": "state.on"}
        },
        {
          "type": "button", "x": 3, "y": 13, "w": 26, "h": 6, "text": "Toggle",
          "events": {"activate": {"route": "local", "target": "on", "map": "toggle"}}
        }
      ]
    }
  }]
}
```

保存为 `out/host/point.json`，在项目根目录运行 `python3 tools/utm-canvas02.py send out/host/point.json`。使用独立的 **AIOS Canvas 0.2**，第一串口应空闲。已有视图时先 `inspect`，核对修订、绘制许可和占位后再组合。串口只承担本地验证，不经过推理服务。

## 图元与布局

[组合编译器](../src/composition.hpp)将整数 VU 布局与画区内部的连续坐标分开。目录声明的 W × H VU 画布的工作区为 `0 ≤ x < W`、`6 ≤ y < H`，外框要完整落入。顶部 6 VU 交给工具栏。底部输入球圆心 (⌊W/2⌋, H−5)、半径 3 VU，同等代价优先避开其外接框，允许精确放置到下沿。见[全屏工作区实测](learning/36-workspace.md)。窗口与组使用相对坐标，行列容器用 `pad` 和 `gap` 排列子项。根卡片的四条边在提交、拖动与恢复时均按 3 VU 网格吸附。子元素仍支持 1 VU 位置，画区内部连续坐标保持原精度。见[当前几何规则](learning/59-grid-and-media.md)。

| 标记 | 几何与内容 | 样式 |
| --- | --- | --- |
| `point` | `x,y,r` | `fill` |
| `line` | `x1,y1,x2,y2`，两端不能重合 | `stroke,width` |
| `circle` | `cx,cy,r` | 填充、描边、线宽 |
| `rect` | `x,y,w,h`，可选圆角半径 `radius` | 填充、描边、线宽 |
| `text` | `x,y,text`，可设 `size`、`align` | `fill`，左中右对齐 |

`graphic.marks` 按数组顺序绘制，按祖先边界裁剪。通用属性包括 `opacity`、旋转角度 `rotation` 和旋转中心 `pivot:[x,y]`。可选 `key` 在画区内唯一。颜色取自发现目录，例如 `paper`、`ink`、`muted`、`red`、`blue`。图元没有独立输入区域。常用容器为 `window/group/row/column`，另有 `text/title/label/rule`。文字仍受本地字形图集覆盖范围限制。

## 绑定与事件

- 容器用 `state` 声明局部初值，最多 16 个布尔或数值项。子节点用 `state.名称` 读取。节点支持 `visible`，标记支持 `mark/键/visible` 和 `mark/键/rotation`。布尔量控制显隐，数值控制旋转。
- `timeA.hour`、`timeA.minute`、`timeA.second` 是东京时间的顺时针角度，起始线段向上。文字节点可绑定 `text` 到 `timeA.hms`。三针和文字共享一次本地采样。详见[指针角度实验](learning/19-canvas-composition.md)。
- 控件带非空 `text`。只接受本地 `route=local`，`target` 写局部变量名。按钮用 `activate`，映射为 `toggle/true/false/reset` 之一。开关用 `changeRequested`，滑块用 `commitRequested`，二者将 `value` 绑定并写回同一变量，滑块另需 `min/max/step`。拖动先预览，提交才写回。重置只恢复目标变量的初值。
- `ops` 支持 `create/patch/move/remove/bind/unbind`。修改已有公开节点时以 `target` 标识。替换画区用 `set.marks` 整组提交。改绑用 `port` 指定 `input/属性`、`mark/键/属性` 或 `event/事件名`，`bind` 另带 `binding`。事务结束时整棵树仍须类型一致。模型不能越过实例边界编辑私有节点。

## 定义与复用

[指针时钟请求生成器](../tools/compose-dial.py)用 `definitions` 声明单个通用开关。参数 `props.caption` 决定显示文字，输入 `inputs.enabled` 绑定父级的 `state.showSeconds`，公开事件 `changed` 映射到局部赋值。窗口另外创建时间文字、复位按钮和 70 个图元，来宾不识别特殊表盘名称。

[目录](../src/prefab.hpp)支持参数、类型化输入、内容槽、事件出口、嵌套与实例私有状态。AI 在一次提交中声明和使用 `local/名称`。系统与 App 来源只允许受信代码注册精确版本。跨来源示例见[宿主测试](../tools/test-prefab.cpp)。未接入 App 安装器、实时业务集合、脚本或任意业务调用。

本地用户可在第一串口用 `ai canvas preview local/Toggle Saved` 和 `ai canvas page 0` 逐页核对，在 60 秒内明确执行 `ai canvas confirm Saved`。同名拒绝覆盖。下次启动用 `ai canvas restore Saved` 将定义装入当前目录，引用 `user/u1000/Saved@1.0.0` 并重新绑定再创建视图。仅导出已实例化、无其他临时定义依赖的模板。保留结构和初始常量，核对参数名、文案占位和几何是否适合保存。详见[导出与恢复实验](learning/20-prefab.md)。

## 事务和预算

单个工具的 UTF-8 参数串至多 65536 字节，每个模型响应最多 8 个工具，所有参数串合计最多 131072 字节。单个画布事务最多 8 项操作和 2 个临时定义，定义数组单独限 8192 字节。详见[异常恢复与防重放](learning/24-stream-recovery.md)。每个画区 1 至 128 个标记，整场景至多 1024 个。公开节点上限 24，公开深度 4。目录上限 32 份定义，依赖深度 4。展开后仍受 64 KiB 批次、512 节点、16 层限制。单行文字上限 160 字节，模板存储上限 16 KiB。

成功返回 `committed` 以及新修订，未变化时可返回 `unchanged`。局部状态和走时不增加场景修订。若收到 `stale_scene`、`stale_viewport`、`stale_catalog`，先重新检查，再根据最新视图决定是否提交。非法图元、错误的依赖、越界、被保护的视图或失败的后续操作都不能提前发布新定义。检查目录、提交成功和实际出图分别验收。
