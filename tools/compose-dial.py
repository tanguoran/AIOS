"""Emit a raw Canvas 0.2 window. Only the reusable toggle is a Prefab."""
import json
import math


def coordinate(value):
    value = round(value, 2)
    return int(value) if value.is_integer() else value


# Build the geometry directly. The guest receives ordinary drawing marks
# and typed sources, never a clock identifier, a loop or executable code.
marks = [
    dict(type="rect", x=0, y=0, w=40, h=40, radius=4, fill="paper"),
    dict(type="circle", cx=20, cy=20, r=18, stroke="ink", width=0.36),
]
for tick in range(60):
    angle = math.tau * tick / 60
    dx, dy = math.sin(angle), -math.cos(angle)
    major = tick % 5 == 0
    inner = 15.2 if major else 16.3
    marks.append(dict(type="line", x1=coordinate(20+inner*dx), y1=coordinate(20+inner*dy),
                      x2=coordinate(20+17*dx), y2=coordinate(20+17*dy),
                      width=0.43 if major else 0.16, stroke="ink" if major else "muted"))
for label, x, y in (("12", 20, 7.5), ("3", 32.5, 20), ("6", 20, 32.5), ("9", 7.5, 20)):
    marks.append(dict(type="text", x=x, y=y, text=label, size=2.7, align="center", fill="ink"))
bindings = {}
for key, y, width, color in (("hour", 11, 1, "ink"), ("minute", 7, 0.62, "blue"), ("second", 5, 0.32, "red")):
    marks.append(dict(type="line", key=key, x1=20, y1=20, x2=20, y2=y,
                      pivot=[20, 20], width=width, stroke=color))
    bindings[f"mark/{key}/rotation"] = f"timeA.{key}"
marks.append(dict(type="point", x=20, y=20, r=0.7, fill="ink"))
bindings["mark/second/visible"] = "state.showSeconds"

template = {
    "name": "Toggle",
    "props": {"caption": {"type": "string"}},
    "inputs": {"enabled": "bool"},
    "events": ["changed"],
    "tree": {
        "type": "switch", "text": {"prop": "caption"},
        "bindings": {"value": {"input": "enabled"}},
        "events": {"changeRequested": {"event": "changed"}},
    },
}
window = {
    "type": "window", "w": 48, "h": 64, "state": {"showSeconds": True},
    "children": [
        dict(type="graphic", name="face", x=4, y=3, w=40, h=40, marks=marks, bindings=bindings),
        dict(type="text", name="time", x=4, y=44, w=40, h=5, style="heading", bindings={"text": "timeA.hms"}),
        dict(type="prefab", name="seconds", ref="local/Toggle", x=4, y=51, w=24, h=7,
             props={"caption": "显示秒针"}, bindings={"enabled": "state.showSeconds"},
             events={"changed": dict(route="local", target="showSeconds", map="value")}),
        dict(type="button", name="reset", x=30, y=51, w=14, h=7, text="复位",
             events={"activate": dict(route="local", target="showSeconds", map="reset")}),
    ],
    "name": "workspace", "x": 56, "y": 15,
}
request = {
    "base_rev": 0, "viewport_rev": 1, "catalog_rev": 1,
    "requires": ["graphics", "bindings", "controls", "prefab", "local_events", "transient_defs"],
    "definitions": [template], "ops": [{"kind": "create", "node": window}],
}
encoded = json.dumps(request, separators=(",", ":"), allow_nan=False)
if len(encoded) > 8192 or '"preset"' in encoded or 'local/Dial' in encoded:
    raise SystemExit("Invalid example request")
print(encoded)
