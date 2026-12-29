"""Enroll one Windows checkout and start its dedicated DeepSeek session."""
import argparse
import asyncio
import hashlib
import http.client
import json
import os
from pathlib import Path
import sys

if __package__:
    from . import vm, win_key
else:
    import vm
    import win_key


def profile(project):
    # Different checkouts and extracted packages must opt in independently.
    if os.name != "nt" or not os.environ.get("LOCALAPPDATA"):
        raise RuntimeError("一键连接需要 Windows 用户配置目录。")
    location = os.path.normcase(str(Path(project).resolve()))
    name = hashlib.sha256(location.encode("utf-8")).hexdigest()[:24]
    return Path(os.environ["LOCALAPPDATA"]) / "AIOS" / "DeepSeek" / (name + ".dpapi")


def enrolled(project):
    return bool(os.name == "nt" and os.environ.get("LOCALAPPDATA") and profile(project).is_file())


def validate_account(key):
    # HTTPSConnection verifies the certificate and never follows redirects.
    # Enrollment only lists models. It never submits a conversation.
    client = http.client.HTTPSConnection("api.deepseek.com", timeout=15)
    try:
        # Some Windows networks reset the preferred IPv6 route in the TLS
        # handshake. Only retry the connection, before sending any HTTP data.
        try:
            client.connect()
        except (ConnectionResetError, TimeoutError):
            client.close()
            client = http.client.HTTPSConnection("api.deepseek.com", timeout=15,
                                                 source_address=("0.0.0.0", 0))
            client.connect()
        client.request("GET", "/models", headers={"Authorization": b"Bearer " + key})
        response = client.getresponse()
        if response.status in (401, 403):
            raise RuntimeError("DeepSeek 拒绝了该密钥，请在开放平台核对 API Key。")
        if response.status != 200:
            raise RuntimeError(f"DeepSeek 模型列表不可用（HTTP {response.status}），请稍后重试。")
        raw = response.read(262145)
        if len(raw) > 262144:
            raise RuntimeError("DeepSeek 返回的模型列表过大。")
        payload = json.loads(raw)
        models = payload.get("data") if isinstance(payload, dict) else None
        if not isinstance(models, list) or not any(
                isinstance(m, dict) and m.get("id") == "deepseek-flash" for m in models):
            raise RuntimeError("此账户的模型列表未包含 deepseek-flash。")
    except (OSError, http.client.HTTPException, ValueError, RecursionError):
        raise RuntimeError("无法验证 DeepSeek 模型列表，请检查网络、系统时间和证书。") from None
    finally:
        client.close()


def enroll(path):
    print("首次配置或更换 DeepSeek Flash 密钥。仅向 api.deepseek.com 查询模型列表。")
    print("验证通过后由 Windows 当前用户加密保存，双击 AIOS.cmd 将自动联网启用。")
    print("提问时会向 DeepSeek 发送问题、近期对话、白板窗口清单和获准的工具结果，可能计费。")
    print("清单默认包含公开窗口标题、类型、位置、大小和状态。可按 K 撤销共享。")
    key = win_key.prompt()
    validate_account(key)
    win_key.save(path, key)
    print("已验证 deepseek-flash 并保存本机设置。")


def settings(project, argv):
    parser = argparse.ArgumentParser(prog="deepseek", description=__doc__)
    parser.add_argument("action", choices=("status", "set", "forget"), default="status", nargs="?")
    action = parser.parse_args(argv).action
    try:
        path = profile(project)
        if action == "set":
            enroll(path)
        elif action == "forget":
            win_key.forget(path)
            print("已清除本机设置。正在运行的会话请用 ai off 关闭或正常关机。")
        else:
            print("DeepSeek Flash 本机配置" + ("已保存" if path.is_file() else "未保存"))
        return 0
    except KeyboardInterrupt:
        print("已取消，原有配置保持不变。")
    except (RuntimeError, ValueError) as error:
        print(error, file=sys.stderr)
    except OSError:
        print("无法访问 Windows 用户配置目录。", file=sys.stderr)
    return 1


class GuestClosed(RuntimeError):
    """The private port closed before the guest made an offer."""


async def activate(reader, writer, path):
    try:
        offer = await asyncio.wait_for(reader.readline(), 60)
        if not offer:
            raise GuestClosed("虚拟机就绪前专用通道已关闭。未发送密钥。")
        if offer != b"AIOS-READY deepseek-flash\n":
            raise RuntimeError("虚拟机的 DeepSeek 握手与预期不符，请核对镜像版本。未发送密钥。")
    except (OSError, ValueError, asyncio.TimeoutError):
        raise RuntimeError("等待来宾就绪失败，请检查网络和镜像。未发送密钥。") from None
    try:
        key = win_key.load(path)
    except (OSError, ValueError):
        raise RuntimeError("无法读取本机密钥，请运行 AIOS.cmd deepseek set 重新配置。") from None
    try:
        # Windows QEMU can turn each byte into its own VirtIO descriptor.
        # Pace long values so a single frame cannot fill the receive queue.
        frame = b"AIOS-KEY " + key + b"\n"
        del key
        for offset in range(0, len(frame), 64):
            if offset:
                await asyncio.sleep(.2)
            writer.write(frame[offset:offset+64])
            await writer.drain()
        del frame
        if await asyncio.wait_for(reader.readline(), 8) != b"AIOS-OK\n":
            raise RuntimeError("未确认云端开启，已停止发送。请检查来宾状态。")
    except (OSError, ValueError, asyncio.TimeoutError):
        raise RuntimeError("密钥通道或配置不可用，请检查来宾网络及本机设置。不会自动重试。") from None


async def _qemu_diagnostic(stream):
    # Drain stderr even after startup so a full pipe can never stall the VM.
    # Only report fixed messages. Never print raw device, disk or channel data.
    causes = (
        (b"sdl failed to initialize audio subsystem",
         "QEMU 无法初始化 SDL 音频。请检查 Windows 音频服务、默认设备和 SDL 音频驱动设置。"),
        (b"directsoundcapture", "QEMU 无法初始化录音设备，请改用只播放的 SDL 音频。"),
        (b"could not initialize directsound", "QEMU 无法初始化 Windows 音频设备。"),
        (b"not a valid audio driver", "QEMU 缺少所选音频驱动，请检查安装。"),
        (b"gtk initialization failed", "QEMU 无法打开 GTK 图形窗口。"),
        (b"failed to get \"write\" lock", "虚拟磁盘写入被锁定，请检查是否已有虚拟机在运行。"),
        (b"cannot allocate memory", "QEMU 无法分配内存，请检查主机可用内存。"),
    )
    hint, tail = "", b""
    while chunk := await stream.read(4096):
        if not hint:
            message = tail + chunk.lower()
            hint = next((text for marker, text in causes if marker in message), "")
            tail = message[-48:]
    return hint


async def launch(path, args):
    guest = await asyncio.create_subprocess_exec(
        *args, stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.PIPE, limit=256, env=vm.guest_environment(args))
    diagnostic = asyncio.create_task(_qemu_diagnostic(guest.stderr))
    failed = closed = False
    try:
        await activate(guest.stdout, guest.stdin, path)
        print("AIOS 已启用 DeepSeek Flash。点击画布底部小球即可提问。", flush=True)
    except RuntimeError as error:
        failed = True
        closed = isinstance(error, GuestClosed)
        print(error, file=sys.stderr, flush=True)
        if guest.returncode is None and not closed:
            print("若虚拟机窗口仍在运行，请先正常关机。", file=sys.stderr, flush=True)
    # A failed handshake must never forcibly stop a guest writing its object disk.
    result = await guest.wait()
    hint = await diagnostic
    if closed:
        print(f"QEMU 已退出（退出码 {result}）。{hint}", file=sys.stderr, flush=True)
    return result or int(failed)


def start(project, args):
    try:
        path = profile(project)
        if not path.is_file():
            enroll(path)
        print("正在启动 AIOS，等待网络和 DeepSeek Flash 专用通道…", flush=True)
        return asyncio.run(launch(path, args))
    except KeyboardInterrupt:
        print("已取消。")
    except (RuntimeError, ValueError) as error:
        print(error, file=sys.stderr)
    except OSError:
        print("无法访问本机配置或启动 QEMU，请检查安装和虚拟机状态。", file=sys.stderr)
    return 1
