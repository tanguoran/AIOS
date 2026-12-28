# 27 · Orbit 怎样在 UTM 里浏览公网

> 本文保留早期镜像的实测步骤。当前 Orbit 的 × 直接结束会话，在空地址框提交网址即可重开。F1 恢复已收起的界面。见[窗口操作](36-workspace.md)和[主动下载到「我的文件」](54-orbit-downloads.md)。

2026-12-21 · AIOS v0.0.6 的独立 ARM64 实验镜像。Linux 6.18.7-aios-orbit，WPE WebKit 2.54.5-1，2 vCPU，2 GiB 内存，1280 × 800。选择 **AIOS Orbit Web**，按 **Ctrl+L**，输入 `www.kernel.org` 并回车。只阅读网页无需模型。首次安装与快捷键见[操作说明](../../DEVELOPMENT.md#直接浏览公网)。

![UTM 中的 AIOS 原生窗口打开 Linux 内核中文文档](orbit/web-zhlinux.png)

## 这次实测到了哪一步

截图由 UTM 抓取独立来宾的显示器。对 UTM 的操作通过虚拟键盘与鼠标送入，网页由来宾中的 WPE 加载。没有向页面注入脚本、绘制指令，也没有把网页发给 DeepSeek。浏览服务和画布在同一台来宾内，本轮 W 使用 C 的自主整窗。原有三种接入对照见[学习记录 26](26-orbit.md)。

| 环境 | 操作 | 证据和限制 |
| --- | --- | --- |
| UTM W | 点击起始页按钮，点 Releases，后退，Ctrl+L 输入裸域名，再访问 Debian 简体中文页面 | [内核官网](orbit/web-kernel.png)出现标题、图片和链接。Releases 页出现 Active kernel releases。Debian 页显示中文、图片和控件 |
| UTM W | 地址栏提交回环地址 | [错误提示](orbit/web-local.png)出现，标题栏仍显示 www.debian.org，现有页面保留 |
| UTM W | 在地址栏输入 `linux kernel documentation`，打开第一条结果，再在网站 Quick search 里输入 `scheduler` 并回车 | [DuckDuckGo 搜索结果](orbit/web-search.png) → Linux 内核文档 → [站内返回 Scheduler 和 CFS Scheduler](orbit/web-query.png)。后者由网站自己的代码更新，不代表已等待全部结果完成 |
| UTM W | 收起、还原、扩大窗口、确认关窗、F1 重开 | 还原保留文档，关窗再开显示无历史的起始页。随后重新输入内核中文文档地址。状态为 `Orbit mode=W private=1` |
| QEMU/HVF W，临时对象盘 | 启动后键入两个完整 HTTPS 地址 | `example.org` 和 `www.kernel.org` 分别得到 document 1、2，第二次 back=1。测试同时要求加载结束、内容区像素发生变化、无多余提交 |
| QEMU/HVF W | 拒绝回环、关窗、重开、关机 | 回环地址无导航或搜索动作。会话样本 `peak_rss_kib=915596 remaining=0 rss_kib=0 fds=0`。再开时 action、document、back、forward 都是 0。串口未出现测试域名。对象盘只读重挂后正常关机 |
| Lima ARM64 独立 TLS 夹具 | 测试专用 CA、错误主机名、不受信任证书、HTTP、顶层表单 POST 和弹窗 | 有效证书可提交。错误主机名不替换已提交地址，缺少信任根时报 TLS 错误，未生成有效网页帧。测试 CA 不进入镜像。此项与 UTM 公网实测分开 |
| 宿主与原系统 | 地址策略、控件、原有回环站点、故障注入和 Canvas 回归 | 策略与控件严格编译、ASan 和 UBSan 检查通过。回归命令见下。无真实模型调用 |

峰值是 [supervisor](../../orbit/launch.cpp) 每 100 ms 读取 UID 1001 至 1003 的 `/proc/<pid>/statm` 常驻页数并求和的样本最大值。共享页会重复计算，采样可能错过尖峰。它既不能代表独占内存，也不能推导任意复杂站点的资源上限。关窗后的 0 只代表这组进程与可见文件描述符已清理。

## 从用户按下回车到真正联网

1. [Browser](../../orbit/browser.cpp) 把地址编辑、选区、网页焦点和已提交 URL 分开。裸域名自动补 HTTPS。普通搜索词只在提交时编码给 DuckDuckGo HTML。当时地址栏使用英文键盘，最多 2048 字节。后续版本已接入[系统输入法和来宾内剪贴板](52-input.md)，宿主剪贴板仍独立。按 Esc 可取消地址编辑。
2. [Session](../../orbit/session.cpp) 分配动作号，经私有 `web.sock` 发给 [Runtime](../../orbit/runtime.cpp)。两端各自按 [site.hpp](../../orbit/site.hpp) 检查。拒绝 IP 字面量、非 HTTPS、非 443、含登录信息的地址等。A/B/C 仍只认回环站点的固定路径。
3. [Engine](../../orbit/engine.cpp) 创建临时 WebKit 网络会话。WPE 的网络进程只看见回环网络。它连接 `127.0.0.1:8877`，发出 CONNECT。网页的子资源不一定触发顶层导航检查，所以网络出口也必须检查目标。
4. [出口进程](../../orbit/egress.cpp) 只从 CONNECT 请求行取主机和端口。头部上限 8192 字节，最多 32 个工作进程。使用来宾 DHCP 提供的解析配置查询 A 记录，逐个检查，跳过私网、环回、共享地址、链路本地、文档网段、多播及其他特殊范围。过滤规则见 [egress.hpp](../../orbit/egress.hpp) 和 [IANA IPv4 特殊用途地址登记表](https://www.iana.org/assignments/iana-ipv4-special-registry/iana-ipv4-special-registry.xhtml)。直接连接刚检查过的 sockaddr，避免再次解析。TCP 拨号最多试三个候选。监听口不对宿主或来宾其他网络开放。
5. 代理建立 TCP 隧道，TLS 在 WebKit 网络栈与站点之间完成。来宾的 CA 根证书文件只读挂入浏览服务。引擎配置 TLS 出错即拒绝，在主文档提交时再次检查实际 URL、证书及错误标志。只在确认提交后更新域名。代理无法读取加密后的请求路径、正文或 Cookie，也不验证隧道内一定运行 HTTPS。
6. 页面进入 WPE 软件缓冲。提交时 Runtime 记录旧帧序号上界，Orbit 清空旧内容和输入状态，等待后续匹配尺寸的帧。Orbit 在自己进程中合成导航栏和网页，给同一帧附上已提交域名。[L6 外框](../../orbit/host.cpp) 校验标签格式并在网页之外绘制，合成后经 fbdev、VirtIO GPU 到 UTM。组件与上下文接口没有网页读取权。

这里有两个不同层次的保证。App Surface 使域名与 Orbit 提交的整窗快照同步。WPE 内部已排队的缓冲没有独立的内容来源证明，快速跨站切换时每一帧的归属仍应增加专项验证。不能把标题栏当作经过完整安全审计的身份认证界面。

## 为什么只给代理一张能上网的网卡

先看文件描述符属于谁，再看创建套接字时所处的网络命名空间。进程切换网络命名空间不会重建已经打开的监听套接字。

```text
启动器  保存来宾 netns fd
    └─ unshare(NEWNET | NEWIPC | NEWUTS) → 启用 lo → bind/listen(127.0.0.1:8877)
          ├─ fork → setns(来宾 netns) → 降权至 1003 → accept4(旧监听 fd)
          │                                          → socket/connect(来宾网络)
          └─ 关闭监听 fd 和 netns fd → unshare(NEWNS) → 挂载、切根、降权至 1002
                                                        → WPE 仅接触回环
```

网络接口仍由来宾内核管理。代理使用原有的 virtio-net 和 NAT。用户在 UTM 看到的是同一个 Linux 系统。WPE 继续使用沙箱和受限文件系统。Web Runtime 不拥有画布的输入设备或显示设备。App 和 Web Runtime 绑定到 supervisor 的寿命，代理和单连接工作进程同样检查父 PID。关窗后等待子进程回收，不将旧会话带到下次 F1。

### 对照 Linux 6.18.7 源码

以下位置在 Lima 的 `~/aios/orbit-build/linux-6.18.7` 核对。行号仅适用于这份内核。

| 入口 | 内核文件与函数 | 建议观察 |
| --- | --- | --- |
| unshare | `kernel/fork.c:3079 ksys_unshare`、`kernel/nsproxy.c:203 unshare_nsproxy_namespaces` | 哪些命名空间被复制，新的 nsproxy 何时安装 |
| socket | `net/ipv4/af_inet.c:254 inet_create`、`net/core/sock.c:2315 sock_net_set` | 新套接字保存的网络实例 |
| setns | `kernel/nsproxy.c:536 SYSCALL_DEFINE2(setns)`、`net/core/net_namespace.c:1525 netns_install` | 当前任务切回原来宾网络后，原监听 fd 仍指向私有回环 |
| accept4 / connect | `net/socket.c:2050 __sys_accept4`、`net/socket.c:2108 __sys_connect`、`net/ipv4/tcp_ipv4.c:224 tcp_v4_connect` | 接入和拨出使用不同网络实例 |
| mount | `fs/namespace.c:3671 do_new_mount`、`fs/namespace.c:3509 do_move_mount` | 浏览卷和来宾根目录在不同进程中如何可见 |
| 退出 | `kernel/exit.c:698 forget_original_parent` | 父进程退出、父死亡信号、subreaper 和后代回收 |

## 两个实际失败

**已经拿到 IP，却得到 Address blocked。** 初版在 fork 代理之前就创建挂载命名空间。虽然代理用 setns 切回了外网，但仍和浏览服务共用挂载树。随后 MS_MOVE 把只读浏览卷移到根目录，代理看不到原有 DHCP 解析配置。临时记录只打印解析结果码，发现 `getaddrinfo` 返回 `-3`（EAI_AGAIN），代理返回 502，空响应被误报成页面策略拒绝。把挂载隔离移到 fork 之后，在浏览服务分支单独执行，重新构建后两个真实站点都出现文档提交和正文像素。正式镜像已移除临时 DNS 调试输出。

**两个网页都成功，脚本仍报错。** 复用 UTM 的 `loglevel=6` 会隐藏 KERN_INFO 级的 ext4 重挂记录。只在临时 QEMU 测试中改用 7，保留原来的只读重挂断言和 UTM 启动参数。日志现在能观察到 `EXT4-fs (vda): re-mounted … ro.` 与 `Power down`。

## 复现与边界

```sh
make orbit-build
make test-orbit-policy test-orbit-controls
make test-orbit test-orbit-extra
make test-orbit-web
make test test-render test-protocol test-cloud test-canvas02 test-assist
```

- [公网回归](../../tools/test-orbit-web.py) 在临时盘发起真实联网，受站点可用性和页面变动影响。检查 `build/logs/orbit-web/orbit-web-serial.log` 的动作、提交、busy、回收顺序，对照同目录截图。脚本只检查文字区域变化等特征，页面内容需要像 UTM 实测一样再目视确认。只排查策略时运行 `make test-orbit-policy`。
- 在正在运行且镜像一致的 UTM 包上执行 `python3 -B tools/utm-orbit.py W console 'ai orbit status'`。应有 `Orbit mode=W private=1`。用 `ai status` 检查网络和云端开关。不要记录私人网址、页面内容或密钥。正常关机用 `python3 -B tools/utm-orbit.py W console poweroff`。
- [依赖清单](../../orbit/packages.lock)锁定 WPE 与运行时包。[浏览卷脚本](../../orbit/disk.sh)额外固定 Debian `fonts-noto-cjk_20240730+repack1-1_all.deb` 的 SHA-256，只提取常规、粗体和版权说明。产物清单为 `out/orbit/SHA256SUMS`。本次镜像 Image、rootfs 和 web.img 的摘要前 12 位依次是 `219e7cfe8cb9`、`ef5bd93b4e4b`、`fa1d0ceab683`。升级时核对 [WPE 发行记录](https://wpewebkit.org/release/)与[安全公告](https://wpewebkit.org/security/)。
- 本次初版 W 适合浏览公开资料。后续播放支持与单标签转接见[记录 31](31-orbit-media.md)。当时仅支持能解析到公网 IPv4 的域名和 443。没有下载、媒体、文件选择、多标签或持久登录。顶层文档导航只允许 GET，站点脚本仍可用 HTTPS fetch/XHR 发数据。搜索词交给搜索引擎，访问会向站点和 DNS 服务暴露必要信息。隐藏窗口仍可联网。关窗清理来宾会话不会撤回已发出的请求。不要在试验版里输入密码、支付信息或敏感内容。
