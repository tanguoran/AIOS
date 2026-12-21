"""Exercise the host JSON adapter with no guest, renderer, Core or network."""

import json
from pathlib import Path
import subprocess
import sys
import unittest


DISCOVER = {"tool": "canvas.discover"}
INSPECT = {"tool": "canvas.inspect"}


def apply(number, base, *ops):
    return {"tool": "canvas.apply", "request_id": number, "base_rev": base,
            "viewport_rev": 1, "purpose": "demo", "fallback": "text", "ops": ops}


def create(**node):
    return {"kind": "create", "target": 0, "node": {"name": "label", "type": "text", **node}}


class ProtocolCLI(unittest.TestCase):
    def exchange(self, *messages):
        data = b"\n".join(item if isinstance(item, bytes) else
                          json.dumps(item, ensure_ascii=False).encode() for item in messages)
        # The final message intentionally has no newline.
        process = subprocess.run([cli], input=data, capture_output=True, timeout=5, check=True)
        self.assertEqual(process.stderr, b"")
        lines = process.stdout.splitlines()
        self.assertEqual(len(lines), len(messages))
        return [json.loads(line) for line in lines]

    def test_catalog_layout_and_replay(self):
        title = "\u4e1c\u4eac"
        op = create(name="card", type="column", style="sky", x=121, y=3, w=36, h=20,
                    pad=2, gap=1, children=[
                        {"name": "city", "type": "text", "text": title, "w": -1, "h": 3},
                        {"name": "time", "type": "text", "data": "time.jst", "w": -1, "h": 6},
                        {"type": "rule", "w": -1, "h": 1},
                    ])
        request = apply(1, 0, op)
        catalog, empty, receipt, replay, scene = self.exchange(DISCOVER, INSPECT, request, request, INSPECT)
        self.assertEqual(catalog["version"], "0.1")
        self.assertIn("column", catalog["types"])
        self.assertIn("time.jst", catalog["data"])
        self.assertNotIn("system.poweroff", catalog["actions"])
        self.assertEqual(empty["root"]["children"], [])
        self.assertEqual(receipt["status"], "committed")
        self.assertEqual(replay, {**receipt, "replay": True})
        self.assertEqual(scene["scene_rev"], 1)
        city, clock, rule = scene["root"]["children"][0]["children"]
        self.assertEqual(rule["name"], "")
        self.assertNotIn("", receipt["created"])
        self.assertEqual(city["text"], title)
        self.assertEqual(clock["id"], receipt["created"]["time"])
        self.assertEqual(clock["bounds"], {"x": 123, "y": 9, "w": 32, "h": 6})

    def test_operations(self):
        add = create(name="toggle", type="switch", w=15, h=5)
        patch = {"kind": "patch", "target": 1, "set": {"text": "Alarm", "style": "toggle"}}
        move = {"kind": "move", "target": 1, "parent": 0, "x": 3, "y": 6}
        bind = {"kind": "bind", "target": 1, "data": "alarm.workday", "action": "alarm"}
        result = self.exchange(apply(1, 0, add), apply(2, 1, patch, move, bind), INSPECT,
                               apply(3, 2, {"kind": "unbind", "target": 1}), INSPECT,
                               apply(4, 3, {"kind": "remove", "target": 1}), apply(5, 4, add),
                               apply(6, 5, {"kind": "clear"}), INSPECT)
        node = result[2]["root"]["children"][0]
        self.assertEqual((node["text"], node["bounds"]["x"], node["action"]), ("Alarm", 3, "alarm"))
        self.assertEqual(result[4]["root"]["children"][0]["action"], "")
        self.assertNotEqual(result[6]["created"]["toggle"], 1)
        self.assertEqual(result[-1]["scene_rev"], 6)
        self.assertEqual(result[-1]["root"]["children"], [])

    def test_rejections_are_atomic(self):
        changes = {"kind": "patch", "target": 1, "set": {"text": "changed"}}
        forbidden = {"kind": "bind", "target": 1, "action": "system.poweroff"}
        _, before, conflict, stale, denied, after = self.exchange(
            apply(1, 0, create(text="sample")), INSPECT, apply(1, 0, create(text="changed")),
            apply(2, 0, changes), apply(3, 1, changes, forbidden), INSPECT)
        self.assertEqual(conflict["error"], "id_conflict")
        self.assertEqual(stale["error"], "stale_scene")
        self.assertEqual((denied["error"], denied["failed_op"]), ("denied", 1))
        self.assertEqual(after, before)

    def test_host_boundary(self):
        values = [b"{", b"x" * 65537, {"tool": "canvas.click"}, {**INSPECT, "trusted": True},
                  apply(1, 0, create(visible=1)), apply(1, 0, create(w=True)),
                  apply(1, 0, create(x=1.25)), apply(1, 0, create(id=7)),
                  apply(1, 0, create(text="a\0b")), apply(1, 0, create(children=[None])),
                  apply(1, 0, *[create()] * 65)]
        results = self.exchange(*values, INSPECT)
        self.assertTrue(all(r["status"] == "rejected" for r in results[:-1]))
        self.assertEqual(results[1]["error"], "limit_exceeded")
        self.assertEqual(results[-1]["scene_rev"], 0)


if __name__ == "__main__":
    cli = Path(sys.argv.pop(1)).resolve()
    unittest.main()
