# 31 · Orbit 单标签跳转、视频解码与虚拟声卡

2026-12-21，在 Apple Silicon 上用 Lima 构建 ARM64 Linux 6.18.7，使用 WPE WebKit 2.54.5-1、GStreamer 1.28.10、QEMU 和 UTM。普通 AIOS 镜像和已运行的旧 Orbit 实例不变。

## 从 Address blocked 追到 WebKit 回调

用户遇到问题时是从地址框前往某个 B 站视频。没有那条完整链接，不能把每一次报错都归因于同一种原因。旧版在本机临时来宾直接访问首页和 `/en` 正常。点视频后，诊断记录出现 `type=new_window reports=1 reason=policy`，页面仍为 `document=1`。旧引擎只给常规导航和响应分支取 request，新窗口分支保留空指针，最后落入拒绝。该诊断中的空地址不能证明原始链接有问题。

[旧镜像受控页面的报错截图](orbit/31-before.png)对应 `result=policy document=1`。另一个独立问题是旧设置禁用了媒体，卷中也缺少播放所需插件。只修跳转仍无法证明视频会动。

### 现在怎样处理

1. 地址输入走 [Browser](../../orbit/browser.cpp) 的编辑、规范化与前往，再由 [Session](../../orbit/session.cpp) 复查公开地址、授权和动作号。网页点击走 App Surface 输入通道，经 [Engine](../../orbit/engine.cpp) 的 `receive` 转为 WPE 事件。两条路径最终都由 WebKit 导航。
2. 对 `NEW_WINDOW_ACTION` 和 `create` 调用 `openHere`。要求当前文档已提交、焦点和映射有效，WebKit 认定为用户手势，并匹配一秒内的鼠标释放、Enter 或空格。自动重复键不续期。一次激活只消费一个目标，拒绝无手势的自动开窗并保留主页面。
3. 仅接收符合策略的 GET。抑制新窗口，保留目标地址，退出回调后在 `tick` 进入同一个 WebView。取消、失焦、隐藏、调整大小和导航会撤销等待中的动作。不会交给脚本一个可操控的第二窗口。先开空白窗口再异步填入目的地的站点不保证兼容。
4. 公网仍需 HTTPS、域名、443、DNS 结果检查和证书验证。文档 GET 限制不等于限制所有网页脚本的请求方法。地址栏、标题栏和诊断仅接收[固定错误码](../../orbit/site.hpp)。输入不合法保留草稿，主文档尚未被替换时保留旧帧。若服务器确实提交了错误响应，就按该文档和状态显示。
5. [错误呈现](../../orbit/controls-paint.cpp) 区分协议、域名、端口、格式、授权、连接、证书、403、其他 HTTP 错误、格式支持和进程故障。窄地址框使用短提示，无地址框时由可信标题栏提示。[UTM 输入明文地址的结果](orbit/31-https.png)显示 HTTPS required。站点自身的登录提示仍由网页绘制。

## 视频、声音和内核分别负责什么

- **视频**　[浏览卷脚本](../../orbit/disk.sh)按[依赖清单](../../orbit/packages.lock)校验包，在独立暂存目录装入 [GStreamer 插件](../../orbit/media.sh)。新增的 m 行用于运行，t 行只供构建自测。测试源、命令行工具和样片不进入成品。卷重建时实际将 MP4（H.264、AAC）和 WebM（VP9、Opus）解码成裸数据。该验证不经过浏览器。
- **网页**　开启媒体、Media Source、内嵌播放及播放手势策略。页面可能先静音播放。WebRTC、设备采集和自动开窗仍关闭。WPE 在来宾内做软件合成，`buffer-rendered` 回调复制 SHM 像素，Runtime 把当前文档的帧交给 [Surface](../../orbit/surface.cpp)。帧归 WPE 管理，回调后不保存裸指针。画布不读取原始码流，模型不接收页面像素、音轨或浏览历史。
- **声音**　解码后的 PCM 经 ALSA plug 到来宾 `hw:0,0`，再由 HDA 输出。新 UTM 包只加 `intel-hda` 和 `hda-output`，无录音设备。[启动器](../../orbit/launch.cpp)在私有挂载里只创建本机的 `controlC0`、`pcmC0D0p` 和可用的 `timer` 设备节点。普通无声卡机器也可播放视频。
- **静音排查**　第一次 QEMU 输出有 91,601 帧双声道样本，但全为零。来宾控制接口读到虚拟编解码器 `1af40012` 的 Master Playback Volume 为 0/74，Switch 为 0。[初始化代码](../../orbit/playback.hpp)通过 `open` 和 `ioctl` 核实驱动、编解码器、控件类型、范围和声道数，仅对此输出设备先设 68/74、再打开播放开关。一次性标记位于来宾 `/run`。临时测试在第二次初始化时保留了重新设定的 17/74 与静音。没有改 macOS 音量。

### Linux 6.18.7 源码入口

在 Lima 的 `~/aios/orbit-build/linux-6.18.7` 内按函数查找。播放 API 可能走 ioctl、写入或 mmap，下面是调试入口，未对每一个系统调用做逐帧追踪。

| 源码 | 调试入口 |
| --- | --- |
| `sound/hda/controllers/intel.c` | `azx_probe` 第 2110 行，PCI 控制器探测 |
| `sound/hda/codecs/generic.c` | `snd_hda_gen_build_controls` 第 5222 行，注册通用混音器控件 |
| `sound/core/control.c` | `snd_ctl_ioctl` 第 1899 行，`snd_ctl_elem_write_user` 进入 `snd_ctl_elem_write` |
| `sound/core/pcm_native.c` | `snd_pcm_ioctl`、`snd_pcm_common_ioctl` 处理参数，`snd_pcm_write`、`snd_pcm_mmap_data` 分别查看写入和映射 |

## 临时盘与 UTM 分开验收

```sh
make orbit-build
python3 -B tools/test-orbit-media.py
make test-orbit-media
make test-canvas-a test-orbit test-orbit-extra test-orbit-web
make test test-render test-protocol test-cloud test-canvas02 test-assist
```

本次均通过。基础回归见 `build/logs/media-base.log`。最终浏览与媒体回归见 `build/logs/media-release.log`、`build/logs/media-both-release.log`。[媒体测试](../../tools/test-orbit-media.py)复用已启动的 Lima 编译机、Buildroot 交叉编译器和项目 FFmpeg，临时 initramfs 覆盖本地[测试站点](../../tools/orbit-media-site.c)。不需要联网推理。用项目的 QEMU 临时盘两次启动，一次无声卡，一次使用 WAV 输出。

- 自动弹窗未改变主文档状态。分别点击 `target=_blank` 和 `window.open` 按钮，两次后退均成功。文档依次为 1 到 5，宿主只提交首次导航与两次后退。这只计宿主动作和提交，无法统计站点内部所有网络请求。
- 检查视频内部像素，排除控件、文案和指针。播放时多个样本不同，暂停时仍有彩色内容且连续静止，恢复后画面继续变化。虚拟声卡输出 `build/logs/orbit-media-audio/guest-output.wav`，48 kHz、16 位，连续三个 100 ms 时间窗测出 440 Hz。没有采集麦克风或核验 Mac 扬声器听感。
- UTM 手动 W 机验证了输入视频链接按回车、点击前往和拒绝 HTTP。独立 **AIOS Orbit Media A** 使用真实 DeepSeek 生成控件，第二串口注入、用毕执行 `ai off`，收到密钥和历史清除回执。未用脚本生成绘制指令。
- 用户未提供具体视频地址，以下用同站公开链接复现操作。本次用首页公开卡片 `BV1wGU8z4Euw`，地址框输入 `www.bilibili.com/video/BV1wGU8z4Euw/` 并点击外置前往，站点转入 `/en/video/…`。正常关闭网页登录提示后，可见以下两帧，相隔约 2.2 秒。站点标有 30 秒预览。未登录，未验证整片、所有清晰度、受保护媒体或其他区域的可用性。

![外置地址框前往后的视频画面](orbit/31-play-a.png)

![相同页面稍后的视频画面与进度](orbit/31-play-b.png)

### 在 UTM 重做

Media A 现已作为日常 **AIOS** 使用，保留原包路径和 UUID。直接双击启动，详见[日常启动](32-daily-aios.md)。以下步骤会调用真实模型并产生用量。

```sh
./ai.command
python3 -B tools/utm-orbit.py WA --scene --media console 'ask 打开 www.bilibili.com/en 。网页窗口尽量铺满剩余画布，地址栏和前往按钮等高并排在窗口外上方，后退、前进和刷新竖排在窗口外左侧，紧凑些。'
python3 -B tools/utm-orbit.py WA --scene --media console 'ai off'
python3 -B tools/utm-orbit.py WA --scene --media console 'ai orbit status'
```

最终实测网页框为 (13,14,143,78) VU，地址框 (13,6,120,7)，前往 (134,6,12,7)。后退、前进、刷新在左侧。坐标是这次模型返回值，每次组合可以不同。

| UTM 操作 | actions | document | shown_document | error |
| --- | ---: | ---: | ---: | --- |
| 首页点视频卡片后 | 1 | 2 | 2 | none |
| 外置后退，手输链接再点前往，等待最终页面 | 3 | 5 | 5 | none |
| 最后回到首页 | 5 | 8 | 8 | none |

`actions` 统计宿主动作，页面点击不会额外调用 AI。跳转可能引起多次文档提交。先等 `busy=0` 和 `document=shown_document`，再看实际画面。两者相等只能证明可见帧属于当前文档，仍要检查视频内部的连续画面。若网页要求登录、预览或静音，先区分站点提示与宿主地址栏错误，不要为此放开网络或设备权限。
