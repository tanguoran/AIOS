"""Keep the checked-in catalog sensitive to registration and binding drift."""
import importlib.util
import json
from pathlib import Path
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location("guide", Path(__file__).with_name("check-capabilities.py"))
guide = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guide)


class GuideTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.catalog = guide.catalog()
        cls.text = guide.DOC.read_text(encoding="utf-8")

    def test_registration_shapes(self):
        registrations = guide.registrations("""
            registry . attach ( "app.test-2", entries, handler);
            std::string name () const override { return "Weather"; }
            Json mcpTools ( ) const override;
            Catalog::descriptor ("weather_today.v2", text, schema);
            function("weather_3-day", description, parameters);
            {{"name", "weather_Forecast"}, {"description", "Check"}, {"inputSchema", object}},
            {{"name", "weather_V2"}, {"inputSchema", object}},
            {{"clientInfo", {{"name","aios"}, {"version", "0.0.6"}}}}
        """)
        self.assertEqual(registrations, ({"app.test-2"},
            {"weather_today.v2", "weather_3-day", "weather_Forecast", "weather_V2"}, {"Weather"}))

    def test_mcp_reference_matches_documented_union(self):
        data = json.loads(guide.DOC.with_name("capabilities.tools.json").read_text(encoding="utf-8"))
        self.assertEqual([t["function"]["name"] for t in data], self.catalog["MCP 函数"])
        for tool in data:
            self.assertEqual(set(tool), {"function", "type"})
            self.assertEqual(tool["type"], "function")
            self.assertEqual(set(tool["function"]), {"description", "name", "parameters"})
            self.assertEqual(tool["function"]["parameters"]["type"], "object")
        self.assertNotRegex(json.dumps(data), r"\b[wdaf]\d+_\d+|\b[a-f0-9]{24}\b")

    def test_mcp_guide_counts(self):
        size = len(self.catalog["MCP 函数"])
        providers = len(self.catalog["MCP 提供方"])
        for phrase, actual in (("{} 个进程内 MCP 提供方", providers), ("合计 {} 个函数", size),
                               ("{} 份函数说明和 JSON Schema", size)):
            stale = self.text.replace(phrase.format(actual), phrase.format(actual+1))
            with self.assertRaisesRegex(ValueError, "stale MCP count"):
                guide.check_tables(stale, self.catalog)

    def test_key_controls_are_local(self):
        actions = {"connect-key", "prefs-key", "key-submit", "key-cancel", "key-lock",
                   "key-forget", "key-remove", "key-field-0", "key-field-1", "key-field-2"}
        self.assertEqual(set(self.catalog["本机密钥界面动作"]), actions)
        tools = guide.DOC.with_name("capabilities.tools.json").read_text(encoding="utf-8")
        for action in actions:
            self.assertNotIn(action, tools)

    def test_launcher_contract(self):
        for group, choices in (("程序坞视图动作", ["show","hide","reset"]), ("Linux 应用动作", ["open","close"]),
                               ("程序坞页签", ["apps","windows"]), ("程序坞预制件", ["grid","compact"]), ("程序坞槽位样式", ["tile","row"]),
                               ("程序坞配色", ["blue","mint","violet","amber","rose","slate"])):
            with self.subTest(group=group):
                self.assertEqual(self.catalog[group], choices)

    def test_desktop_arguments_match_launcher(self):
        data = json.loads(guide.DOC.with_name("capabilities.tools.json").read_text(encoding="utf-8"))
        schemas = {row["function"]["name"]: row["function"]["parameters"] for row in data}
        app, dock = schemas["linux_app"], schemas["dock_card"]
        card = dock["properties"]
        slot = card["slots"]["items"]
        for schema in (app, dock, card["position"], slot):
            self.assertFalse(schema["additionalProperties"])
        self.assertEqual(set(app["properties"]), {"action", "app", "window"})
        self.assertEqual(set(app["required"]), {"action", "app"})
        self.assertEqual(set(card), {"action", "view", "position", "preset", "accent", "slots"})
        self.assertEqual(set(slot["required"]), {"key", "x", "y", "w", "h"})
        self.assertEqual(set(slot["properties"]), {"key", "x", "y", "w", "h", "style", "tone"})
        for group, param in (("Linux 应用动作", app["properties"]["action"]), ("程序坞视图动作", card["action"]),
                             ("程序坞页签", card["view"]), ("程序坞预制件", card["preset"]),
                             ("程序坞槽位样式", slot["properties"]["style"]), ("程序坞配色", card["accent"]),
                             ("程序坞配色", slot["properties"]["tone"])):
            self.assertEqual(param["enum"], self.catalog[group])

    def test_media_and_tool_boundaries(self):
        self.assertEqual(set(self.catalog["推理后端服务"]), {"Search","Transcribe","Prepare","Erase"})
        self.assertIn("web_search", self.catalog["MCP 函数"])
        self.assertTrue(set(self.catalog["推理后端服务"]).isdisjoint(self.catalog["MCP 函数"]))
        formats = [ext for k, v in self.catalog.items() if k.startswith("所选附件 · ") for ext in v]
        self.assertEqual(len(formats), len(set(formats)))
        self.assertTrue({"png","docx","txt"}.issubset(formats))
        self.assertNotIn("deb", formats)
        with self.assertRaises(ValueError):
            guide.checked_guide(self.text.replace(chr(96)+"Erase"+chr(96),"Erase only"), self.catalog)

    def test_live(self):
        self.assertEqual(guide.checked_guide(self.text, self.catalog), self.text)

    def test_new_capability_needs_semantics(self):
        for group, value in (("Core IPC", "calendar.export @ guest_runtime"),
                             ("MCP 函数", "calendar_export"),
                             ("MCP 提供方", "app.calendar"),
                             ("字段与通知动作", "memo.export"),
                             ("仅本机画板动作", "drawing.export"),
                             ("Orbit 私有下载事件", "NewTransferEvent"),
                             ("本机应用安装消息", "NewInstallMessage"),
                             ("终端外观私有消息", "GUI_TERMINAL_DEMO"),
                             ("本机密钥界面动作", "key-export"),
                             ("设置只读项", "battery_level")):
            with self.subTest(group=group):
                extra = dict(self.catalog)
                extra[group] = self.catalog[group] + [value]
                with self.assertRaisesRegex(ValueError, value.split()[0]):
                    guide.checked_guide(self.text, extra)

    def test_generated_names_do_not_count_as_documentation(self):
        head, index = self.text.split(guide.START)
        partial = head.replace("`calculator.press`", "a key") + guide.START + index
        with self.assertRaisesRegex(ValueError, "calculator.press"):
            guide.checked_guide(partial, self.catalog)

    def test_stale_index_and_damaged_boundary(self):
        original = self.text.replace("`system.objects @ guest_runtime`", "`missing`")
        self.assertNotEqual(original, self.text)
        self.assertEqual(guide.checked_guide(original, self.catalog), self.text)
        with self.assertRaisesRegex(ValueError, "boundaries"):
            guide.checked_guide(self.text + guide.END, self.catalog)

    def test_detects_source_changes(self):
        read = guide.read

        def changed(path):
            src = read(path)
            if path == "src/core.cpp":
                return src.replace('"system.settings"', '"system.preference"')
            if path == "src/system_settings.hpp":
                return src.replace('"wifi"', '"radio"')
            return src

        with patch.object(guide, "read", changed):
            new = guide.catalog()
            self.assertIn("system.preference @ guest_runtime", new["Core IPC"])
            self.assertIn("radio", new["设置只读项"])
            with self.assertRaisesRegex(ValueError, "system.preference"):
                guide.checked_guide(self.text, new)

    def test_semantic_tables_are_checked(self):
        for before, after in (("`system.status` | user", "`system.status` | admin"),
                              ("`system_time` |", "`clock_extra` |"),
                              ("`notice.dismiss`、`notice.snooze`", "`notice.dismiss`"),
                              ("`network` | 网络连接", "`network`、`link` | 网络连接")):
            with self.subTest(before=before):
                text = self.text.replace(before, after, 1)
                self.assertNotEqual(text, self.text)
                with self.assertRaises(ValueError):
                    guide.checked_guide(text, self.catalog)

    def test_local_input_contract(self):
        self.assertEqual(self.catalog["系统输入源"], ["English", "Chinese", "Japanese"])
        self.assertEqual(set(self.catalog["本机文本事件"]), {"Copy", "Cut", "Text", "Paste"})
        changed = self.text.replace("| `Paste` | Ctrl+V", "| `Paste`、`PasteAll` | Ctrl+V", 1)
        self.assertNotEqual(changed, self.text)
        with self.assertRaisesRegex(ValueError, "local editor events"):
            guide.checked_guide(changed, self.catalog)
        read = guide.read
        def missing(path):
            source = read(path)
            return source.replace("GUI_COPY", "GUI_MISSING") if path == "src/linux_wire.h" else source
        with patch.object(guide, "read", missing):
            with self.assertRaisesRegex(ValueError, "Linux text transports"):
                guide.catalog()

    def test_folder_slot_is_documented_in_the_desktop_contract(self):
        self.assertIn("folders", self.catalog["system.desktop 分区"])
        # A mention elsewhere in the file card guide cannot stand in for the
        # desktop ownership and wire limits in the registered slot table.
        missing = self.text.replace("| `folders` |", "| `files-demo` |", 1)
        self.assertNotEqual(missing, self.text)
        with self.assertRaisesRegex(ValueError, r"system\.desktop"):
            guide.checked_guide(missing, self.catalog)

    def test_local_file_contract(self):
        self.assertIn("system.files @ guest_runtime", self.catalog["Core IPC"])
        self.assertNotIn("system.files", self.catalog["MCP 提供方"])
        self.assertNotIn("purge", self.catalog["文件变更动作"])
        self.assertIn("trash.purge", self.catalog["system.files 操作"])
        read = guide.read

        def changed(path):
            source = read(path)
            if path == "src/file_store.cpp":
                return source.replace('op=="root.get"', 'op=="root.open"')
            if path == "src/file_operations.cpp":
                return source.replace('"restore_version"', '"new_version"')
            return source

        with patch.object(guide, "read", changed):
            new = guide.catalog()
            self.assertIn("root.open", new["system.files 操作"])
            self.assertIn("new_version", new["文件变更动作"])
            with self.assertRaisesRegex(ValueError, r"new_version, root\.open"):
                guide.checked_guide(self.text, new)

    def test_terminal_and_local_app_contract(self):
        self.assertIn("app.terminal", self.catalog["MCP 提供方"])
        data = json.loads(guide.DOC.with_name("capabilities.tools.json").read_text(encoding="utf-8"))
        params = [t["function"]["parameters"] for t in data
                  if t["function"]["name"] == "terminal_style"]
        # Keep this an appearance-only capability, even when the launcher is available.
        self.assertEqual(params, [{
            "type": "object", "additionalProperties": False, "minProperties": 1,
            "properties": {
                "theme": {"type": "string", "enum": ["midnight", "paper", "forest", "solar"]},
                "cursor": {"type": "string", "enum": ["block", "beam", "underline"]},
                "font_size": {"type": "integer", "minimum": 10, "maximum": 28},
            },
        }])
        entries = self.catalog["Linux 兼容入口"]
        self.assertIn("terminal @ /usr/bin/aios-terminal @ 1012", entries)
        self.assertEqual([value for value in entries if value.startswith("app")],
                         [f"app{i} @ /app/.entry @ {1013+i}" for i in range(6)])
        self.assertTrue({"read.block", "write.block"} <= set(self.catalog["system.files 操作"]))

    def test_linux_entry_and_uid(self):
        for before, after in (("/usr/bin/wechat", "/usr/bin/test"), ("`1011`", "`1010`")):
            with self.subTest(before=before):
                text = self.text.replace(before, after, 1)
                self.assertNotEqual(text, self.text)
                with self.assertRaisesRegex(ValueError, "Linux launch catalog"):
                    guide.checked_guide(text, self.catalog)

    def test_key_mismatch(self):
        read = guide.read

        def changed(path):
            data = read(path)
            if path == "src/service_types.hpp":
                return data.replace('"backspace"', '"erase"')
            return data

        with patch.object(guide, "read", changed), self.assertRaisesRegex(ValueError, "calculator keys differ"):
            guide.catalog()


if __name__ == "__main__":
    unittest.main()
