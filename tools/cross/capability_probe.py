"""Check the documented MCP union against model-facing descriptors in an isolated WA guest."""
import argparse
import importlib.util
import json
import os
from pathlib import Path

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, write
import vm


def snapshot(target, expected):
    tools = {}

    def collect(offered, windows):
        # Preserve the shape of parameter constraints, never any frame reference.
        # This callback receives only schemas and synthetic test windows.
        labels = {w["ref"]: "<"+w["role"]+">" for w in windows if "ref" in w}

        def normalize(item):
            if isinstance(item, list):
                return [normalize(x) for x in item]
            if isinstance(item, dict):
                return {k: normalize(v) for k, v in item.items()}
            return labels.get(item, item) if isinstance(item, str) else item

        for tool in offered:
            fn = tool["function"]
            name = fn["name"]
            require(tool["type"]=="function" and fn.get("description") and fn["parameters"]["type"]=="object",
                    "Incomplete runtime descriptor "+name)
            # Prefer the initial, unconstrained full catalog with a WebView
            # present. Do not replace it with the post-write restricted list.
            if name not in tools or ("<web_card>" in labels.values() and len(offered)>1):
                tools[name] = normalize(tool)

    def exercise(ask, run, monitor, serial):
        def status(cards, board, names, replies):
            if not replies:
                require("system_status" in names, "One-time grant did not expose system_status")
                return "system_status", {}
            require("system_status" not in names, "Storage grant was retained after use")

        def create(cards, board, names, replies):
            if not replies:
                require("system_status" not in names and "canvas_web_inspect" not in names,
                        "Unexpected storage or view grant")
                return write(make("Sample", "<section>Sample</section>", "section{padding:16px}", 12))
            require(replies[0]["verified"] and len(cards)==1, "Missing synthetic view")

        def inspect(cards, board, names, replies):
            if not replies:
                require("canvas_apply" not in names and "canvas_web_inspect" in names,
                        "Wrong scope before inspection")
                return "canvas_inspect", {}
            require("canvas_apply" in names, "Missing native transaction schema after inspection")

        run("ai share status", "Storage state permitted for next question only.")
        ask("Check storage availability", status)
        ask("Draw a sample WebView", create)
        ask("Check the usable canvas", inspect)
        run("ai orbit status", "actions=0", "document=0")

    wc.check(target, "WA", scenario=exercise, catalog_probe=collect)
    require(set(tools)==set(expected), "Check tool differences "+str(sorted(set(expected)^set(tools))))
    print("PASS", target, len(tools), "documented MCP functions observed in WA", flush=True)
    return [tools[name] for name in sorted(tools)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    parser.add_argument("--export", action="store_true", help="Write sanitized examples to the build directory")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    spec = importlib.util.spec_from_file_location("guide", vm.PROJECT/"tools/check-capabilities.py")
    guide = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(guide)
    expected = guide.catalog()["MCP 函数"]
    sample = vm.PROJECT / "docs/capabilities.tools.json"
    reference = None if args.export else json.loads(sample.read_text(encoding="utf-8"))
    for arch in vm.ARCHES if args.arch=="all" else (args.arch,):
        schemas = snapshot(arch, expected)
        if reference is None:
            reference = schemas
        require(schemas == reference, "MCP parameters changed. Review docs/capabilities.md and "
                "regenerate the examples with tools/cross/capability_probe.py all --export")
        print("PASS", arch, "MCP descriptions and parameter schemas", flush=True)
        if args.export:
            dest = Path("build")/("capabilities-"+arch+".json")
            dest.write_bytes((json.dumps(schemas, ensure_ascii=False, indent=2)+"\n").encode("utf-8"))


if __name__ == "__main__":
    main()
