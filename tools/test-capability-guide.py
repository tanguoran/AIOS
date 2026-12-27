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

    def test_live(self):
        self.assertEqual(guide.checked_guide(self.text, self.catalog), self.text)

    def test_new_capability_needs_semantics(self):
        for group, value in (("Core IPC", "calendar.export @ guest_runtime"),
                             ("MCP 函数", "calendar_export"),
                             ("MCP 提供方", "app.calendar"),
                             ("字段与通知动作", "memo.export"),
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
