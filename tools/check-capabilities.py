#!/usr/bin/env python3
"""Build and check the public capability index directly from the registered names.

This runs with the Python standard library only. No images, user profiles, model
credentials or live MCP sessions are needed. An unrecognised declaration is an
error and must be added to this extractor when introducing a new registration style.
"""
import argparse
import difflib
import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / "docs/capabilities.md"
START, END = "<!-- capability-index -->", "<!-- /capability-index -->"


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


def capture(source, pattern):
    result = re.search(pattern, source, re.S)
    if not result:
        raise ValueError("unrecognised declaration " + pattern)
    return result.group(1)


def strings(source):
    return [v for v in re.findall(r'"([^"\n]*)"', source) if v]


def array(source, name):
    body = capture(source, r"\b"+name+r"\s*(?:\[\])?\s*=\s*\{(.*?)\}\s*;")
    return strings(body)


def names(source, name):
    body = capture(source, r"\b"+name+r"\s*=\s*names\((.*?)\)\s*;")
    return "".join(re.findall("'([^']*)'", body)).split()


def equivalent(label, one, two):
    if sorted(one) != sorted(two):
        raise ValueError(f"{label} differ, inspect {sorted(set(one)^set(two))} and duplicates")


def registrations(source):
    """Resolve literal MCP providers and the two tool declaration forms."""
    # Keep in step with mcp::detail::nameOK. Do not infer tools from the
    # clientInfo.name or serverInfo.name fields in the protocol handshake.
    name = r'"([A-Za-z0-9_.-]{1,128})"'
    apps = set()
    if re.search(r"\bmcpTools\s*\(\s*\)", source):
        apps.update(re.findall(r'\bname\s*\(\s*\)\s*const\s*override\s*\{\s*return\s+' + name, source))
    servers = set(re.findall(r'\bregistry\s*\.\s*attach\s*\(\s*' + name, source))
    tools = set(re.findall(r'\b(?:descriptor|function)\s*\(\s*' + name, source))
    if '"inputSchema"' in source:
        tools.update(re.findall(r'\{\s*"name"\s*,\s*' + name +
                                r'\s*\}\s*,\s*\{\s*"(?:description|inputSchema)"', source))
    return servers, tools, apps


def catalog():
    core = read("src/core.cpp")
    services = read("src/service_types.hpp")
    store = read("src/personal_store.cpp")
    bindings = read("src/service_bindings.hpp")
    markup = read("orbit/widget-markup.hpp")
    composition = read("src/composition.hpp")
    orbit = read("orbit/controls.cpp")
    app = read("src/native_binding.cpp")
    viewport = read("src/viewport_compile.hpp")
    data = {}

    regs = capture(core, r"Capability\s+registry\[\]\s*=\s*\{(.*?)\};")
    rows = re.findall(r'\{\s*"([^"]+)"\s*,\s*Operation::(\w+)\s*,\s*Access::(\w+)\s*\}', regs)
    if len(rows) != regs.count("{") or len({r[0] for r in rows}) != len(rows):
        raise ValueError("incomplete or duplicate Core registry")
    data["Core IPC"] = [name+" @ "+priv for name, op, priv in rows]
    files = read("src/file_store.cpp").split("FileStore::dispatch(",1)[1].split("FileStore::call(",1)[0]
    data["system.files 操作"] = sorted(set(re.findall(r'\bop\s*==\s*"([a-z_.]+)"',files)))
    data["文件变更动作"] = array(read("src/file_operations.cpp"),"actions_allowed")
    media = read("src/cloud_media.hpp")
    operations = capture(media, r"enum Kind\s*\{([^{}]*)\}")
    data["推理后端服务"] = [v.strip() for v in operations.split(",")]
    routes = re.findall(r"case MediaInput::(\w+)\s*:", read("src/inference.cpp"))
    equivalent("media service dispatch", data["推理后端服务"], routes)
    for kind, label in (("image","图片"), ("layout","版面文档"), ("text","其他文档")):
        data["所选附件 · "+label] = array(media, kind+"Extensions")
    modes = read("src/system_settings.hpp")
    option_table = capture(modes, r"Option\s+catalog\[\]\s*=\s*\{(.*?)\};")
    options = re.findall(r'\{\s*"(\w+)"\s*,\s*"[^"]+"\s*,\s*(true|false)\s*\}', option_table)
    if len(options) != option_table.count("{") or len(set(k for k, _ in options)) != len(options):
        raise ValueError("incomplete or duplicate settings catalog")
    data["设置可切换项"] = [key for key, enabled in options if enabled=="true"]
    data["设置只读项"] = [key for key, enabled in options if enabled=="false"]
    data["system.desktop 操作"] = sorted(set(re.findall(r'\bop\s*[!=]=\s*"(\w+)"',
        store.split("PersonalStore::desktop(", 1)[1].split("PersonalStore::preferences(", 1)[0])))
    desktop = store.split("PersonalStore::desktop(", 1)[1].split("PersonalStore::preferences(", 1)[0]
    data["system.desktop 分区"] = sorted(set(re.findall(r'\bscope\s*[!=]=\s*"(\w+)"', desktop)))
    installed = capture(read("src/linux_catalog.h"), r'gui_apps\[GUI_COUNT\]\s*=\s*\{(.*?)\};')
    clients = re.findall(r'\{\s*"([a-z0-9_-]+)"\s*,\s*"[^"]+"\s*,\s*"(/usr/bin/[a-z0-9_-]+|/app/\.entry)"'
                         r'\s*,\s*"([a-z0-9_-]+)"\s*,\s*(\d+)\s*\}', installed)
    if (len(clients) != installed.count("{") or len({a[0] for a in clients}) != len(clients)
            or len({a[3] for a in clients}) != len(clients)):
        raise ValueError("invalid Linux launch catalog")
    data["Linux 兼容入口"] = [name+" @ "+exe+" @ "+uid for name, exe, user, uid in clients]
    desktop = read("src/desktop_tools.hpp")
    for group, key, section in (("程序坞视图动作", "action", "card"), ("Linux 应用动作", "action", "app"),
                                ("程序坞页签", "view", "card"), ("程序坞预制件", "preset", "card"), ("程序坞槽位样式", "style", "slot")):
        schema = capture(desktop, r'auto '+section+r'=objectSchema\(\{(.*?)\);')
        data[group] = strings(capture(schema, r'\{"'+key+r'",.*?"enum",\{(.*?)\}'))
    data["程序坞配色"] = array(desktop, "tones")
    data["system.settings 操作"] = sorted(set(re.findall(r'\bop\s*[!=]=\s*"(\w+)"',
        store.split("PersonalStore::preferences(", 1)[1].split("PersonalStore::call(", 1)[0])))
    data["system.objects 操作"] = sorted(set(re.findall(r'\bop\s*[!=]=\s*"([\w.]+)"',
        store.split("PersonalStore::call(", 1)[1])))
    data["widget.progress 操作"] = sorted(set(re.findall(r'\bverb\s*[!=]=\s*"(\w+)"', core)))
    nav = core.split("case Operation::web_access:",1)[1].split("#endif",1)[0]
    data["web.access 操作"] = sorted(set(re.findall(r'\b(?:op|action)(?:\.substr\(.*?\))?\s*[!=]=\s*"(\w+) ?"',nav)))

    # Find literal registrations in the production trees, including future
    # providers in their own app directory. Test fixture and experiment tools
    # must never be mistaken for model-callable capabilities.
    servers, tools, providers = set(), set(), set()
    for folder in sorted(ROOT.iterdir()):
        if not folder.is_dir() or folder.name.startswith(".") or folder.name in (
                "build","tools","out","docs","prototype","package","configs","board"):
            continue
        for path in sorted(folder.rglob("*")):
            if path.suffix not in {".cpp",".hpp",".cc",".h"} or path.name.startswith("test"):
                continue
            attached, described, native = registrations(path.read_text(encoding="utf-8"))
            servers.update(attached)
            tools.update(described)
            providers.update(native)
    if "app." in servers:
        if not providers:
            raise ValueError("no MCP App provider found")
        servers.remove("app.")
        servers.update("app."+x.lower() for x in providers)
    data["MCP 提供方"] = sorted(servers)
    data["MCP 函数"] = sorted(tools)
    # Local, compositor-owned input is deliberately outside model discovery.
    languages = capture(read("src/ime.hpp"), r"enum class Language\s*\{([^}]+)\}")
    data["系统输入源"] = [s.strip() for s in languages.split(",")]
    events = capture(read("src/native_event.hpp"), r"enum Type\s*:\s*int\s*\{(.*?)\}")
    event_names = [s.strip() for s in events.split(",") if s.strip()]
    data["本机文本事件"] = event_names[event_names.index("Cancel")+1:]
    wire = capture(read("src/linux_wire.h"), r"enum gui_type\s*\{(.*?)\}")
    install = capture(read("src/app_install.hpp"), r"enum\s+class\s+Op\s*:\s*unsigned\s*\{(.*?)\};")
    data["本机应用安装消息"] = [v.split("=")[0].strip() for v in install.split(",") if v.strip()]
    data["终端外观私有消息"] = re.findall(r"\bGUI_(?:TERMINAL|STYLE)_\w+\b", wire)
    data["Linux 文本事件"] = re.findall(r"\bGUI_(?:TEXT|PASTE|COPY|CUT|SELECTION)\b", wire)
    equivalent("Linux text transports", data["Linux 文本事件"],
               ["GUI_"+s.upper() for s in data["本机文本事件"]+["Selection"]])
    data["业务字段类型"] = array(services, "kinds")
    data["字段与通知动作"] = array(services, "actions")
    data["仅本机画板动作"] = array(services, "drawingEdits")
    if set(data["仅本机画板动作"]).intersection(data["字段与通知动作"]):
        raise ValueError("local drawing edits must not become model actions")
    meta = read("src/personal_tools.hpp")
    data["对象管理动作"] = strings(capture(meta,r'auto actions=Json::array\(\{(.*?)\}\)')) + re.findall(
        r'actions\.push_back\("([^"]+)"\)',meta)
    data["按键值"] = array(services, "calculatorKeys")
    parser = read("src/calculator.hpp")
    data["计算常数与函数"] = re.findall(r'\bname\s*==\s*"([a-z]+)"', parser)
    data["日程重复规则"] = list(dict.fromkeys(re.findall(
        r's\.repeat\s*!=\s*"(\w+)"', read("src/personal_data.hpp"))))
    device = capture(read("src/local_services.hpp"), r'Json out=\{\{"ok",true\},\{"os"(.*?)return out;')
    device += capture(store, r'if\(op=="device"\)\{(.*?)return info.dump')
    fields = re.findall(r'\{"(\w+)",|(?:out|info)\["(\w+)"\]', device)
    data["设备查询字段"] = ["os"] + [a or b for a, b in fields]
    equivalent("calculator keys", data["按键值"], names(markup,"calcKeys"))
    aliases = capture(markup,r"const keyAliases=new Map\(\[(.*?)\]\);")
    data["按键别名"] = [a+" → "+b for a,b in re.findall(r"\['([^']+)','([^']+)'\]",aliases)]
    units = {}
    unit_table = capture(parser,r"Unit units\[\]=\{(.*?)\};")
    for unit,dimension in re.findall(r'\{"([^"]+)","([a-z]+)",',unit_table):
        units.setdefault(dimension,[]).append(unit)
    for dim, values in units.items():
        data["换算 · "+dim] = values

    ports = re.findall(r'\{"([^"]+)"(?:,"([^"]+)")?\}',capture(bindings,r"ServicePort ports\[\]=\{(.*?)\};"))
    equivalent("record properties", [key for key, _ in ports], names(markup,"recordProperties"))
    data["记录属性"] = [key for key, _ in ports]
    data["可编辑属性 → 卡片事件"] = [key+" → "+event for key,event in ports if event]
    data["设备属性"] = names(markup,"deviceProperties")
    data["按钮动作"] = names(markup,"actionTypes")
    data["基础读绑定"] = re.findall(r"\['([^']+)',",capture(markup,r"bindingKinds=new Map\(\[(.*?)\]\)"))
    data["基础输入绑定"] = sorted(set(re.findall(r"d\.bind==='([^']+)'",markup))-set(data["记录属性"]))
    data["基础输入事件"] = sorted(set(re.findall(r"command\(ev,'([^']+)'", read("orbit/widget-markup.hpp"))))
    key_controls = re.findall(r'\baction[!=]="(key-[a-z0-9-]+)"', read("src/key_dialog.hpp"))
    key_controls += re.findall(r'\ba=="([a-z-]+-key)"', read("src/protocol_main.cpp"))
    data["本机密钥界面动作"] = sorted(set(key_controls))
    data["设置视图动作"] = strings(capture(read("src/settings_tools.hpp"),r'"enum",\{("show".*?)\}'))
    data["日程查询模式"] = strings(capture(meta,r'"mode".*?"enum",\{("calendar".*?)\}'))
    data["HTML 元素"] = names(markup,"htmlTags")
    data["SVG 元素"] = names(markup,"svgTags")
    data["绑定属性"] = names(markup,"bindingAttrs")
    data["主题变量"] = list(dict.fromkeys(re.findall(r'(--aios-[a-z-]+):', read("orbit/widget-sdk.hpp"))))
    web = read("src/web_card_tools.hpp")
    data["WebView 操作"] = strings(capture(web, r"auto kindsOffered=Json::array\(\{(.*?)\}\)"))+strings(
        capture(web,r"for\(auto op:\{(.*?)\}\)kindsOffered"))
    data["兼容元素"] = array(read("src/web_card.hpp"),"kinds")
    data["兼容按钮绑定"] = array(read("src/web_card.hpp"),"actions")
    equivalent("button bindings", data["按钮动作"], data["兼容按钮绑定"]+array(bindings,"watchButtons")+array(bindings,"drawingButtons")+["calculator.press"])

    data["Canvas 0.2 场景操作"] = array(composition,"operations")
    data["Canvas 0.2 节点"] = array(composition,"types")
    data["原生图元"] = list(dict.fromkeys(re.findall(r'm\.type=="(\w+)"',composition)))
    events = capture(composition, r'eventName\(const string& type\)\{(.*?)\}')
    data["原生事件"] = [a+" → "+b for a,b in re.findall(r'type=="(\w+)"\?"(\w+)"',events)]
    data["事件映射"] = sorted(set(re.findall(r'n\.eventMap\s*[!=]=\s*"(\w+)"',read("src/protocol.cpp"))))
    data["原生时间源"] = re.findall(r'src!="(timeA\.\w+)"',composition)
    data["图元颜色"] = array(composition,"colors")
    data["布局节点"] = strings(capture(viewport, r'\{"type",option\(\{(.*?)\}\)'))+re.findall(
        r'types\.push_back\("(\w+)"\)',app)+strings(capture(app,r'for\(auto t:\{(.*?)\}\)types\.push_back'))
    for field in ("tones","shapes","variants","displays"):
        data["布局 · "+field]=array(viewport,field)
    windows = capture(read("orbit/host.cpp"),r'Host::windowActions\(\) const \{(.*?)\n\}')
    data["窗口动作"] = sorted(set(strings(windows))-{"pending","closed","hidden","collapsed","visible"})
    data["Orbit 公开端口"] = []
    data["Orbit 内部端口"] = []
    ids = array(orbit,"ids")
    for part,details in re.findall(r'add\(Part::(\w+),([^;)]+)\)', orbit):
        name="tabA."+part.lower()
        data["Orbit 内部端口" if details.endswith(",false") else "Orbit 公开端口"].append(name)
    equivalent("Orbit ports",ids,data["Orbit 公开端口"]+data["Orbit 内部端口"])
    wire = capture(read("orbit/download_wire.hpp"), r"enum\s+Event\s*:\s*uint32_t\s*\{(.*?)\};")
    data["Orbit 私有下载事件"] = [v.split("=")[0].strip() for v in wire.split(",") if v.strip()]
    data["Orbit 显隐条件"] = list(dict.fromkeys(strings(capture(orbit,r'c\.conditions=\{(.*?)\};'))))
    data["Orbit 预制件"] = re.findall(r'"(app/orbit/[^"]+)"',orbit)
    data["Orbit 整体布局"] = re.findall(r'\{"(\w+)","[^"]+",\{\d+,\d+,\d+,\d+\}',orbit)
    for group, group_items in data.items():
        if not group_items or len(set(group_items))!=len(group_items):
            raise ValueError("empty or duplicate list in "+group)
    return data


def render(data):
    rows = [START, "", "| 来源或能力组 | 数量 | 当前声明 |", "| --- | ---: | --- |"]
    for name, values in data.items():
        items = " ".join("`"+v+"`" for v in values)
        rows.append(f"| {name} | {len(values)} | {items} |")
    return "\n".join(rows+["", END])


def check_tables(head, data):
    """A name in an unrelated example is not a substitute for a registry row."""
    def entries(section, level="##"):
        start = head.partition("\n"+level+" "+section+"\n")[2]
        if not start:
            raise ValueError("missing capability table: "+section)
        # Only the first table belongs to the declaration, later tables
        # contain argument examples and references to the same names.
        for line in start.partition("\n| ---")[2].splitlines()[1:]:
            if not line.startswith("|"):
                break
            cells = [v.strip() for v in line.split("|")[1:-1]]
            yield [re.findall(r"`([^`\n]+)`", cell) for cell in cells], cells

    ipc = [key+" @ "+cells[1] for names, cells in entries("Core 注册表") for key in names[0]]
    equivalent("Core IPC access in guide", ipc, data["Core IPC"])
    for section, level, group in (("system.desktop 的所有子操作", "###", "system.desktop 分区"),
                                   ("本机文件服务", "##", "system.files 操作"),
                                   ("本机应用安装消息", "####", "本机应用安装消息"),
                                   ("终端外观私有消息", "####", "终端外观私有消息"),
                                   ("文件变更动作", "###", "文件变更动作")):
        equivalent(section, [key for names, _ in entries(section, level) for key in names[0]], data[group])
    programs = [" @ ".join(col[0] for col in names[:3]) for names, _ in entries("程序坞和原生 Linux 窗口")
                if len(names) >= 3 and all(len(col)==1 for col in names[:3])]
    equivalent("Linux launch catalog in guide", programs, data["Linux 兼容入口"])
    events = [key for names, cells in entries("系统输入") for key in names[0]]
    equivalent("local editor events in guide", events, data["本机文本事件"])
    functions, providers = [], set()
    for names, cells in entries("模型工具"):
        if len(names[0]) != 1 or len(names[1]) != 1:
            raise ValueError("each model tool needs exactly one provider and function")
        providers.add(names[0][0])
        functions.extend(names[1])
    equivalent("MCP tools in guide", functions, data["MCP 函数"])
    equivalent("MCP providers in guide", providers, data["MCP 提供方"])
    # The quick reference and the schema link are outside the generated
    # index. Keep any counts they quote in sync with the actual table.
    for pattern, total in ((r"(\d+) 个进程内 MCP 提供方", len(providers)),
                           (r"合计 (\d+) 个函数", len(functions)),
                           (r"(\d+) 份函数说明和 JSON Schema", len(functions))):
        if any(int(value) != total for value in re.findall(pattern, head)):
            raise ValueError("stale MCP count in the guide, expected " + str(total))
    fields = [value for names, cells in entries("本机系统应用") for value in names[1]]
    actions = [value for names, cells in entries("本机系统应用") for value in names[2]]
    equivalent("service fields in guide", fields, data["业务字段类型"])
    equivalent("service actions in guide", actions, data["字段与通知动作"]+data["仅本机画板动作"])
    options = [key for names, cells in entries("设置") for key in names[0]]
    equivalent("settings in guide", options, data["设置可切换项"]+data["设置只读项"])


def checked_guide(original, data):
    head, sep, tail = original.partition(START)
    if not sep or original.count(START)!=1 or original.count(END)!=1 or END not in tail:
        raise ValueError("missing capability index boundaries in "+str(DOC))
    _, _, foot = tail.partition(END)
    written = set(re.findall(r"`([^`\n]+)`",head+foot))
    mandatory = ("推理后端服务", "所选附件 · 图片", "所选附件 · 版面文档", "所选附件 · 其他文档",
                 "Core IPC", "system.files 操作", "文件变更动作", "system.objects 操作", "MCP 提供方", "MCP 函数",
                 "业务字段类型", "字段与通知动作", "设置可切换项", "设置只读项", "本机密钥界面动作",
                 "system.settings 操作", "system.desktop 操作", "system.desktop 分区", "Linux 兼容入口",
                 "程序坞视图动作", "Linux 应用动作", "程序坞页签", "程序坞预制件", "程序坞槽位样式", "程序坞配色",
                 "本机应用安装消息", "终端外观私有消息", "widget.progress 操作", "web.access 操作",
                 "对象管理动作", "WebView 操作", "Canvas 0.2 场景操作", "原生图元",
                 "Orbit 公开端口", "Orbit 内部端口", "Orbit 私有下载事件", "窗口动作", "系统输入源", "本机文本事件", "Linux 文本事件")
    missing = {v.split(" @ ")[0] for k in mandatory for v in data[k]} - written
    if missing:
        raise ValueError("document these capabilities in docs/capabilities.md before rebuilding the index: "+
                         ", ".join(sorted(missing)))
    check_tables(head, data)
    return head + render(data) + foot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write",action="store_true",help="refresh the generated index after editing the guide")
    mode.add_argument("--json",action="store_true",help="print the source inventory")
    mode.add_argument("--check",action="store_true",help="check the guide and generated index (default)")
    args = parser.parse_args()
    data = catalog()
    if args.json:
        print(json.dumps(data, ensure_ascii=False, indent=2))
        return 0
    original = DOC.read_text(encoding="utf-8")
    expected = checked_guide(original, data)
    if args.write:
        if original!=expected:
            DOC.write_bytes(expected.encode("utf-8"))
    elif original!=expected:
        print("Capability inventory changed. Review docs/capabilities.md then run tools/check-capabilities.py --write.",
              file=sys.stderr)
        for line in difflib.unified_diff(original.splitlines(),expected.splitlines(),n=0):
            print(line[:200],file=sys.stderr)
        return 1
    print("PASS capability guide: %d Core entries, %d MCP tools, %d service actions, %d groups" %
          (len(data["Core IPC"]),len(data["MCP 函数"]),len(data["字段与通知动作"]),len(data)))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, IndexError) as exc:
        sys.exit("Capability inventory error: "+str(exc))
