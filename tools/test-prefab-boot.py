"""Save a user Prefab, cold boot from the same disposable disk and rebind it."""
import importlib.util
import json
from pathlib import Path
import re
import socket
import tempfile

spec = importlib.util.spec_from_file_location("cloud_test", Path(__file__).with_name("test-cloud.py"))
cloud = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cloud)
canvas = cloud.canvas
LOCAL = "local/Toggle"
SAVED = "user/u1000/Saved@1.0.0"
DEFINITION = {
    "name": "Toggle",
    "tree": {
        "type": "window", "w": 40, "h": 16, "state": {"flag": True},
        "children": [{
            "type": "switch", "name": "TransientName", "text": "First caption",
            "x": 4, "y": 4, "w": 32, "h": 8,
            "bindings": {"value": "state.flag"},
            "events": {"changeRequested": {"route": "local", "target": "flag", "map": "value"}},
        }],
    },
}


def response(serial, command):
    reply = serial.command("ai canvas " + command, "CP {")
    match = re.search(rb"CP (\{[^\r\n]+\})", reply)
    if not match:
        raise RuntimeError("Missing JSON response")
    return json.loads(match.group(1))


def create(serial, ref, caption=None):
    node = {"type": "prefab", "ref": ref, "name": "test", "x": 8, "y": 15, "w": 40, "h": 16}
    request = {"base_rev": 0, "viewport_rev": 1, "catalog_rev": 1 if ref == LOCAL else 2,
               "ops": [{"kind": "create", "node": node}]}
    if ref == LOCAL:
        request["definitions"] = [DEFINITION]
    if caption:
        node["props"] = {"caption1": caption}
    data = json.dumps(request, separators=(",", ":")).encode("ascii")
    serial.command(f"ai canvas begin {len(data)}", "CP ready")
    for i in range(0, len(data), 96):
        serial.wait(serial.send("ai canvas chunk " + data[i:i+96].hex()), b"CP chunk", cloud.PROMPT)
    result = response(serial, "apply")
    if ref == SAVED and not caption:
        if result != {"status": "rejected", "error": "type_mismatch"}:
            raise RuntimeError(f"Expected a missing caption rejection, got {result}")
        check_scene(serial, 2)
        return
    if result.get("status") != "committed":
        raise RuntimeError(f"Could not instantiate {ref}: {result}")
    check_scene(serial, 2, ref)


def check_scene(serial, catalog, ref=None):
    view = response(serial, "inspect")
    if (view["scene_rev"] != int(bool(ref)) or view["catalog_rev"] != catalog or
            [node["ref"] for node in view["ai_nodes"]] != ([ref] if ref else [])):
        raise RuntimeError(f"Unexpected scene: {view}")


def exercise_switch(monitor, name):
    # Window at (8,15), switch at relative (4,4), centered at y=23 VU.
    monitor.move(800, 350)
    before = monitor.snapshot(name + "-on")
    monitor.click(14 * 8, 23 * 8)
    monitor.move(800, 350)
    after = monitor.snapshot(name + "-off")
    i = 3 * (23 * 8 * canvas.WIDTH + 14 * 8)
    if before[i:i+3] != bytes.fromhex("315eee") or after[i:i+3] != b"\xff" * 3:
        raise RuntimeError("Expected initial on state and working local switch")
    return before


def boot(directory, restore):
    name = "prefab-restore" if restore else "prefab-save"
    with cloud.launch(directory, None) as vm:
        serial = cloud.Serial(vm, None)
        try:
            with socket.socket(socket.AF_UNIX) as sock:
                canvas.connect(vm, sock, directory / "qmp")
                with sock.makefile("rwb") as pipe:
                    monitor = canvas.Monitor(pipe)
                    serial.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=",
                                cloud.PROMPT, timeout=40)
                    run = serial.command
                    run("ai status", "cloud=off key=missing")
                    check_scene(serial, 1)
                    if restore:
                        run("ai canvas restore Saved", "CP restored " + SAVED)
                        check_scene(serial, 2)
                        create(serial, SAVED)
                        create(serial, SAVED, "New label after restart")
                        frame = exercise_switch(monitor, name)
                    else:
                        create(serial, LOCAL)
                        frame = exercise_switch(monitor, name)
                        run("ai canvas confirm Saved", "CP failure")
                        run("ai canvas preview local/Toggle Saved", "CP template Saved@1.0.0")
                        preview = response(serial, "page 0")
                        label = preview["tree"]["children"][0]["text"]
                        if (label != {"prop": "caption1"} or preview["props"]["caption1"] !=
                                {"type": "string"} or "TransientName" in str(preview)
                                or "First caption" in str(preview)):
                            raise RuntimeError("Preview did not remove instance data")
                        run("ai canvas confirm Saved", "CP saved")
                        run("ai canvas preview local/Toggle Saved", "CP template Saved@1.0.0")
                        run("ai canvas confirm Saved", "CP save failed")
            serial.wait(serial.send("poweroff"), b"EXT4-fs (vda): re-mounted", b" ro.", b"Power down")
            if vm.wait(timeout=10) != 0:
                raise RuntimeError("QEMU exited with an error")
            return frame
        finally:
            if vm.poll() is None:
                vm.kill()
            serial.save(name)


def main():
    canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        original = boot(directory, False)
        disk = directory / "objects.img"
        inode = disk.stat().st_ino
        restored = boot(directory, True)
        if disk.stat().st_ino != inode:
            raise RuntimeError("Disposable disk was replaced between boots")
        canvas.compare(original, restored, 19*8, 19*8, 25*8, 8*8, "New caption rendered")
        print("PASS explicit confirmation, no overwrite, cold restore and local event rebinding")


if __name__ == "__main__":
    main()
