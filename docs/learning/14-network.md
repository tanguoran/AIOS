# 14　从一张 VirtIO 网卡到一次 HTTPS 请求

**实验目标**　把网卡、IPv4 租约、DNS 与 TLS、模型授权分开验证。来宾启动无需等待网络。没有密钥也可以在用户明确请求时验证到服务端的 HTTPS 通路。

前置阅读见[系统启动](03-initramfs.md)、[VirtIO 与 ext4](09-virtio-ext4.md)和[串口与画布](13-protocol-workbench.md)。内核源码位置按项目使用的 Linux 6.18.7 标注。

## 两种联网入口

| 入口 | 网络与显示 | 持久数据 |
| --- | --- | --- |
| `python3 tools/package-utm.py` | 生成 `out/AIOS-Cloud.utm`，名称为 AIOS Cloud。由 UTM 提供原生图形、串口、共享 NAT 与接口隔离 | 新包自己的 `Data/objects.img` |
| `tools/run-cloud.sh` | 直接运行 QEMU，用户态 NAT，串口使用当前终端 | `out/state/cloud.img` |
| `python3 tools/package-utm.py --offline` | 仅在目标不存在时生成无网卡的 `out/AIOS-Protocol.utm` | 独立盘，已有包会拒绝覆盖 |

先完成 `make build`。重新打包 Cloud 前先彻底关闭这台虚拟机。更新沿用已有的配置、UUID、网卡地址和对象盘。脚本不修改其他包，不注册或拉起 UTM。原来的串口启动与图形回归都无需联网。

根据 UTM 5.0.9 的[网络配置结构](https://github.com/utmapp/UTM/blob/v5.0.9/Configuration/UTMQemuConfigurationNetwork.swift#L84-L113)，本项目选用 `Mode=Shared`、`Hardware=virtio-net-pci`、`IsolateFromHost=true`、空 `PortForward`。[参数生成代码](https://github.com/utmapp/UTM/blob/v5.0.9/Configuration/UTMQemuConfiguration%2BArguments.swift#L1187-L1226)把它们映射到 `vmnet-shared,isolated=on`。该方式需要 UTM 具备 macOS 网络权限。Emulated 模式的同一隔离选项会产生 `restrict=on`，同时阻断[经宿主向外路由](https://www.qemu.org/docs/master/system/invocation.html)。命令行采用 `-netdev user,id=nat,ipv6=off`。两者都不建立入站端口转发。接口隔离和 NAT 无法替代出站访问控制，特别是用户态网络可以通过虚拟网关访问宿主服务。

直接启动时优先使用 QEMU Cocoa 窗口。项目中的 UTM 框架入口没有 Cocoa 前端，默认回退到 `vnc://127.0.0.1:5907`。**此 VNC 监听仅限回环且无口令，同机其他用户也可能操作画布。** 共享宿主上建议使用 UTM 或 `AIOS_DISPLAY=none tools/run-cloud.sh`。后者保留来宾图形硬件和串口，禁用宿主图形输出。VNC 只承载显示和键鼠，密钥输入走串口。

## 启动、租约和恢复

[inittab](../../board/virt/overlay/etc/inittab) 将 /run 挂成 tmpfs，以 `once` 方式启动 [aios-net](../../board/virt/overlay/etc/aios-net)。BusyBox init 不等它完成就能启动 Core、Shell 和画布。只有内核命令行包含独立参数 `aios.net=1` 才配置网络。网卡存在本身不足以开启联网。

1. 脚本启用回环和 eth0，通过 `/sys/class/net/eth0/carrier` 等待链路。网卡延迟出现时每两秒重试。udhcpc 在前台模式运行，脚本持有它的 PID。
2. udhcpc 借助 `AF_PACKET` 在尚无本机地址时发送 DHCP 报文。服务器提供地址、子网掩码、网关和 DNS。[租约钩子](../../board/virt/overlay/etc/aios-dhcp)只处理 eth0，不执行 DHCP 下发的命令。
3. `bound`、`renew` 通过 ifconfig 配置地址和掩码，`ip route replace` 设置默认路由。前者主要通过 `ioctl`，后者经 `NETLINK_ROUTE`。脚本在 /run 内先写临时文件，再通过同一文件系统的重命名发布解析器配置、地址和状态。Buildroot 的 `/etc/resolv.conf` 已指向 `../run/resolv.conf`。
4. 链路断开、租约被拒或过期时撤销旧地址和解析器配置。配置失败还会创建 `/run/aios-dhcp-retry`，监督脚本据此结束旧客户端并重新请求租约。没有 DHCP 时，离线工作台仍可操作。

| 文件 | 内容与含义 |
| --- | --- |
| `/run/aios-net` | `offline` 表示未启用，启动早期缺失也按离线处理。`connecting` 表示等待链路或租约。`ready` 表示已配置 IPv4、网关和 DNS |
| `/run/aios-ip` | 有效租约的 IPv4 地址。失效后移除 |
| `/run/resolv.conf` | DHCP 提供的 DNS 地址，每个地址单独一行。失效后移除 |

这些文件只在本次启动有效。读取时先检查状态。链路变化到状态更新有轮询延迟，`ready` 无法证明 DNS 可达、证书可信或账户可用。

## 数据流与内核调试

把 VirtIO 收发队列与相机 ISP 的缓冲队列对照。驱动先把可用缓冲区放入接收队列，虚拟设备写完后提交完成项，NAPI 按预算收割。发送方向由内核持有 skb，直到虚拟设备报告消耗完描述符，驱动才能回收相关资源。应用通过套接字传输数据，不能直接操作这些缓冲区。

| 观察点 | Linux 6.18.7 源码与函数 |
| --- | --- |
| 网卡注册与接收 | `drivers/net/virtio_net.c` 的 `virtnet_probe`、`virtnet_poll`、`virtnet_receive`、`receive_buf` |
| DHCP 初始广播 | `net/packet/af_packet.c` 的 `packet_sendmsg` |
| HTTPS 建连与写入 | `net/ipv4/tcp_ipv4.c` 的 `tcp_v4_connect`，`net/ipv4/tcp.c` 的 `tcp_sendmsg`，`net/ipv4/ip_output.c` 的 `ip_queue_xmit` |
| 设备发送 | `net/core/dev.c` 的 `__dev_queue_xmit` 经驱动的 `ndo_start_xmit` 到 `drivers/net/virtio_net.c` 的 `start_xmit` |
| 随机数 | `drivers/char/hw_random/virtio-rng.c` 的 `probe_common`、`request_entropy`、`random_recv_done`。两种联网入口都提供 VirtIO RNG，用户空间通过内核随机数接口取用 |

把 `out/images/vmlinux` 载入调试器可离线定位符号，例如 `lldb -b -o 'image lookup -n virtnet_probe' out/images/vmlinux`。看不到网卡先核对构建结果。串口调试目标默认不带网卡，复现驱动断点需另开带 VirtIO 网卡的调试实例，使用临时盘和模拟凭据。

```sh
grep -E '^CONFIG_(PACKET|INET|VIRTIO_NET|HW_RANDOM_VIRTIO|FW_CFG_SYSFS)=y' out/images/linux.config
grep -E '^CONFIG_(UDHCPC|IFCONFIG|IP)=y' out/images/busybox.config
python3 tools/test-package.py
```

## TLS、密钥和最小实验

1. 启动 Cloud，观察串口的 `AIOS: eth0 ready ip=`。在 `AIOS >` 输入 `ai status`，检查 `net=ready` 和实际地址。断网后再次检查，并验证恢复后能重新获得地址。仅切断宿主外网时，虚拟链路和 DHCP 仍可能正常。
2. 需要探测服务器时输入 `ai probe`。[HTTPS 客户端](../../src/inference.cpp)使用 libcurl 校验证书链和主机名，禁用跟随重定向，读取 `/etc/ssl/certs/ca-certificates.crt`。探测向选定端点发起不含 Authorization 的 `GET /models`。HTTP 401 也证明已完成 TLS 握手并收到 HTTP 响应。若校验失败，先检查来宾 RTC、证书有效期和信任根。
3. UTM 包不附带密钥。推荐在宿主运行 `make connect`，由[第二串口](17-ai-shell.md)握手并在本次会话启用默认模型。也可手动配置。确认端点后，在串口单独输入 `ai key`，等到无回显提示再输入密钥。不要把密钥拼在命令后。显式执行 `ai on` 才启用云端问答。结束时执行 `ai off`，清除会话内凭据与历史。
4. 命令行可选用 `~/.config/aios/deepseek.key`，或让 `AIOS_KEY_FILE` 指向仓库外的独立普通文件。文件须归当前用户所有、权限精确为 0600、非符号链接，只放一行密钥。脚本打开只读描述符 9，使用 `fstat` 检查同一文件，传给 QEMU 的参数为 `-fw_cfg name=opt/aios/key,file=/dev/fd/9`。参数、磁盘、UTM 配置均无需保存密钥值。

Linux 的 `drivers/firmware/qemu_fw_cfg.c` 在 `fw_cfg_register_file` 注册二进制属性，`fw_cfg_sysfs_read_raw` 负责读取，权限为 `S_IRUSR`。[启动逻辑](../../src/conversation.cpp)在降权前读取 `/sys/firmware/qemu_fw_cfg/by_name/opt/aios/key/raw`。**清空应用内密钥不会移除虚拟固件中的原始条目**，来宾 root 在该次虚拟机运行期间仍可读取。不要保存含密钥的快照或导出内存。需要撤销注入时完全退出 QEMU，再以不带密钥的配置启动。

## 模拟服务与验收边界

[本机 HTTPS 模拟服务](../../tools/cloud_fixture.py)只绑定随机的 127.0.0.1 端口。它临时生成包含 10.0.2.2 和 127.0.0.1 的证书及随机模拟凭据，供 QEMU 用户态网络和宿主测试访问。临时信任根只用于隔离测试，不安装进交付镜像。测试可观察 `server.events` 和 `server.errors`，不输出密钥或请求体。模拟服务可以测到分片重组、工具往返、取消、超时与异常断流。真实云服务可用性、UTM 共享网络和账户权限须分别验收。

继续阅读[推理接口与流式处理](15-inference.md)和[模型工具与画布权限](16-ai-tools.md)。
