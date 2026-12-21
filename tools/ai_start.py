"""Start the project's one daily UTM guest and enable its existing AI session."""
import argparse
import fcntl
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import termios
import time


ROOT = Path(__file__).resolve().parents[1]
ORBIT = runpy.run_path(str(ROOT / "tools/utm-orbit.py"))
Guest = ORBIT["Guest"]

# Check the package location as well as the id before any power operation.
# The original serial-only guest may have the same display name.
CONTROL = """
on run argv
    set wantedUUID to item 1 of argv
    set wantedName to item 2 of argv
    set wantedPath to item 3 of argv
    set shouldStart to item 4 of argv is "start"
    tell application "UTM"
        if shouldStart then activate
        repeat with guestVM in virtual machines
            if (id of guestVM) is wantedUUID then
                set vmFile to get file of guestVM
                set vmPath to POSIX path of vmFile
                considering case
                    if vmPath is not wantedPath and vmPath is not (wantedPath & "/") then return "mismatch"
                    if (name of guestVM) is "AIOS Orbit Media A" and wantedName is "AIOS" and (status of guestVM) is stopped then
                        reload configuration guestVM
                    end if
                    if (name of guestVM) is not wantedName then return "mismatch"
                end considering
                set currentState to status of guestVM
                if shouldStart and currentState is stopped then
                    start guestVM
                    return "starting"
                end if
                return currentState as text
            end if
        end repeat
    end tell
    return "unregistered"
end run
"""


def control(guest, identifier, start):
    result = subprocess.run(
        ["/usr/bin/osascript", "-", identifier, guest.title, str(guest.path.resolve()),
         "start" if start else "poll"],
        input=CONTROL, text=True, capture_output=True, check=True, timeout=35)
    return result.stdout.strip()


def ensure_started(guest, identifier):
    deadline = time.monotonic() + 60
    may_start = True
    opened = False
    while time.monotonic() < deadline:
        state = control(guest, identifier, may_start)
        if state == "started":
            return
        if state == "unregistered" and may_start:
            if not opened:
                # Only register this exact verified package. Never import a copy.
                subprocess.run(["/usr/bin/open", "-a", "UTM", str(guest.path.resolve())],
                               check=True, timeout=15)
                opened = True
        elif state in ("starting", "resuming"):
            may_start = False
        elif state in ("paused", "pausing", "stopping"):
            raise SystemExit("AIOS 正在暂停或关机，请先在 UTM 恢复或等关机完成。")
        elif state == "stopped":
            raise SystemExit("AIOS 启动后又停止了，请查看 UTM 窗口中的提示。")
        else:
            raise SystemExit("UTM 中的实例与项目 AIOS 不一致，已停止。")
        time.sleep(.6)
    raise SystemExit("等待 UTM 启动 AIOS 超时，请检查 UTM 窗口。")


def wait_for_canvas(guest):
    # A running QEMU process does not imply that Linux has opened ttyAMA1.
    # Only HELLO is repeatable. Never retry a key or a user action.
    deadline = time.monotonic() + 35
    while True:
        try:
            with guest.port(key=True, boot=False) as fd:
                ORBIT["auth"].exchange(fd, b"AIOS-HELLO\n", b"AIOS-READY\n")
            return
        except (SystemExit, OSError, termios.error):
            if time.monotonic() >= deadline:
                raise SystemExit("AIOS 的 AI 串口尚未就绪，未读取密钥。") from None
            time.sleep(.6)


def session_status(guest):
    # Consume only the fixed status fields. Never echo the guest console.
    with guest.port(boot=False) as fd:
        reply = ORBIT["canvas"].shell_reply(fd, "ai status")
    states = re.findall(rb"^net=(\S+) ip=\S+ cloud=(on|off) key=(loaded|missing|clearing) "
                        rb"model=\S+ endpoint=\S+ timeout_ms=\d+\b", reply, re.MULTILINE)
    if len(states) != 1:
        raise SystemExit("AIOS 忙碌或状态不明确，未再发送密钥。")
    net, cloud, key = states[0]
    if (cloud, key) == (b"on", b"loaded"):
        return True, net == b"ready"
    if (cloud, key) == (b"off", b"missing") and b" turn=active" not in reply:
        return False, net == b"ready"
    raise SystemExit("当前 AI 会话正在使用或清理凭据，已保留原状态。")


def launch(guest, check_only):
    if not guest.path.is_dir():
        raise SystemExit("未找到日常 AIOS 包。首次部署请运行 make utm，已有数据时请先检查包路径。")
    if check_only:
        # Diagnostics never boot, register or load a key.
        guest.connect(True)
        return
    identifier = guest.checked()
    print("正在打开 AIOS …", flush=True)
    ensure_started(guest, identifier)
    wait_for_canvas(guest)
    enabled, online = session_status(guest)
    if enabled:
        print("AI 已开启，保留当前画布和对话。")
    else:
        guest.connect(False)
        enabled, online = session_status(guest)
        if not enabled:
            raise SystemExit("未能确认 AI 已开启，请查看来宾状态。")
        print("AIOS 已开启 AI。")
    if not online:
        print("来宾网络尚未就绪，联网后即可提问。")


def main():
    parser = argparse.ArgumentParser(prog="./ai.command", description="启动固定的 AIOS 并开启 AI")
    parser.add_argument("--check", action="store_true", help="仅验证运行中来宾的握手，不开机、不读取密钥")
    args = parser.parse_args()
    os.chdir(ROOT)
    # The same lock covers boot, both serial ports and the final state check.
    with Path(__file__).open("rb") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            print("AIOS 启动脚本正在运行，请稍候。")
            return
        launch(Guest("WA", scene=True, media=True), args.check)


if __name__ == "__main__":
    try:
        main()
    except subprocess.SubprocessError:
        sys.exit("无法控制 UTM，请检查 UTM 状态和 macOS 自动化权限。")
    except (OSError, ValueError, TypeError, KeyError, termios.error):
        sys.exit("无法核对 AIOS 的本地镜像或串口。")
