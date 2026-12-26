"""Crash and regrant regression for saved cards, Windows QEMU and a temporary disk.

Run after AIOS.cmd orbit-build. The probe modifies one translation unit in a
temporary directory. Only the first boot gets the extra archive. No fault
switch, fake service, or probe binary goes into a published guest.
"""
import argparse
import gzip
import os
from pathlib import Path
import subprocess
import tempfile
import time

import orbit_compile as compiler
import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, write
from image import Archive

FAULTS = ("channel", "read", "stall", "regrant", "reconnect")


def inject(fault):
    """Patch only the delivery boundary. Leave validation and SQL intact."""
    unit = "orbit/card_manager"
    if fault == "read":
        unit = "orbit/card_services"
        anchor = 'auto state=service({{"op","read"},{"key",v.object}});'
        once = 'static bool fired=false; if(!fired){fired=true;state=Json::object();'
    elif fault == "regrant":
        anchor = 'auto load=service({{"op","read"},{"key",c.object}});'
        once = 'static int reads=0; if(++reads==2){load=Json::object();'
    else:
        anchor = 'bool CardsHost::send(Card& c,const Json& data){'
        once = 'static bool fired=false; if(!fired&&data.value("type","")=="bound"){fired=true;'
    action = {"channel": "return false;", "stall": "return true;"}.get(fault, "")
    code = Path(unit + ".cpp").read_text(encoding="utf-8")
    require(code.count(anchor) == 1, "Inspect the new projection path before injecting a fault")
    if fault == "reconnect":
        # Force the next client to queue its Hello before the compositor's
        # next poll. A transient socket loss can otherwise be missed entirely.
        code = "#include <poll.h>\n#include <unistd.h>\n" + code
        hello = 'if(wire=="WIDGET/1"){'
        require(code.count(hello) == 1, "Inspect the new producer handshake")
        code = code.replace(hello, hello + r'''
            if(c.connected)std::fprintf(stderr,"WIDGET_STALE_HANDSHAKE\n");
        ''')
        action = r'''
            c.server->disconnect();
            pollfd listener{c.server->fd(),POLLIN,0};
            if(::poll(&listener,1,5000)>0 && (listener.revents&POLLIN)){
                ::usleep(60000);
                std::fprintf(stderr,"WIDGET_RECONNECT_QUEUED\n");
            }
            return false;
        '''
    snippet = once + 'std::fprintf(stderr,"WIDGET_FAULT ' + fault + '\\n");' + action + '}'
    return unit, code.replace(anchor, anchor + "\n" + snippet)


def overlay(arch, fault, directory):
    # A single patched unit must agree with every linked object on class
    # layout. Editing an unrelated header during a long suite can break ABI.
    root = compiler.compile_orbit(arch, check_only=True)
    unit, code = inject(fault)
    env, cxx, libs = compiler.toolchain(arch)
    program = compiler.PROGRAMS["aios-protocol"]
    obj = root / "obj"
    source = directory / "probe.cpp"
    replacement = directory / "probe.o"
    binary = directory / "aios-protocol"
    objects = [replacement if u == unit else obj / (u + ".o") for u in program]
    require(unit in program and all(p.is_file() for p in objects if p != replacement),
            "Run AIOS.cmd orbit-build for this architecture first")
    source.write_text(code, encoding="utf-8")
    subprocess.run([*cxx, "-c", source, "-o", replacement], check=True, env=env)
    subprocess.run([*cxx, *objects, *libs, "-pthread", "-s", "-o", binary], check=True, env=env)
    compiler.compile_orbit(arch, check_only=True)
    content = binary.read_bytes()
    compiler.verify_elf(arch, content)
    extra = Archive()
    extra.add("usr/bin/aios-protocol", content, 0o100755)
    extra.add("TRAILER!!!", mode=0)
    return gzip.compress(extra.data, compresslevel=3, mtime=0)


def check_projection(run, monitor, *, visible=True, restarted=False):
    end = time.monotonic() + 22
    while True:
        current = wc.state(run)
        frame = wc.frame(monitor)
        readings = []
        for row in current["cards"]:
            x, y, w, h = row[3]
            pixels = wc.ctx.window_pixels(monitor, frame, (x+1, y+3, w-2, h-4))
            readings.append((row[0], row[1], row[4], row[11], pixels.count(bytes.fromhex("671499"))))
        if (len(readings) == 3 and not current["pending"] and current["ports"] == visible and
                all(ready and (rev == 1 and ink > 60 if visible else rev == 0 and ink == 0)
                    for _, _, ready, rev, ink in readings)):
            print("PASS projection", "reboot" if restarted else "visible" if visible else "revoked",
                  "(slot, generation, ready, revision, text pixels)", readings, flush=True)
            return {r[0]: r[1] for r in readings}
        require(time.monotonic() < end, "Missing or stale projection " + str(readings))
        time.sleep(.3)


def scenario(fault):
    def exercise(ask, run, monitor, serial):
        def create(cards, board, names, replies):
            if not replies:
                html = '<textarea id="x" data-bind="document.body"></textarea>'
                css = 'textarea{color:#671499;font:bold 26px/36px sans-serif;width:100%;height:88px;padding:12px}'
                return write(*(dict(make("Doc "+str(n), html, css, 15),
                                    data=[dict(kind="document", id="x", value="SAMPLE "+str(n))])
                               for n in range(1, 4)))
            require(len(replies) == 1 and not names and replies[0].get("record_committed") is True,
                    "No durable receipt or second mutation offered")
            reply = replies[0]
            if fault == "regrant":
                require(reply.get("verified"), "Normal projection failed before revocation")
            else:
                require(reply.get("status") == "unconfirmed" and not reply.get("verified") and
                        reply.get("error") == "projection_unconfirmed", "Failed projection mislabeled")

        def inventory(cards, board, names, replies):
            if not replies:
                return "system_objects_list", dict(kind="document")
            require(len(replies[0]["items"]) == 3 and not replies[0]["more"], "Write replay or missing data")

        ask("Display my three sample documents", create)
        ask("Check my documents", inventory)
        generations = check_projection(run, monitor)
        if fault == "reconnect":
            log = serial.path.read_bytes()
            require(log.count(b"WIDGET_RECONNECT_QUEUED") == 1, "Replacement producer did not queue")
            require(b"WIDGET_STALE_HANDSHAKE" not in log, "Replacement inherited old connection state")
        if fault == "regrant":
            run("ai canvas cards revoke", "CP revoked")
            check_projection(run, monitor, visible=False)
            run("ai canvas cards enable", "CP unavailable")
            time.sleep(.6)
            check_projection(run, monitor, visible=False)
            run("ai canvas cards enable", "CP enabled")
            check_projection(run, monitor)
        else:
            require(generations == {0: 2, 1: 1, 2: 1}, "Unexpected restart of a sibling WebView")
        require(serial.path.read_bytes().count(("WIDGET_FAULT " + fault).encode()) == 1,
                "Probe did not reach its intended failure boundary exactly once")

        def restart(run, monitor, serial, rows):
            require(len(rows) == 3, "Unexpected restored set")
            check_projection(run, monitor, restarted=True)
        return restart
    return exercise


def run(arch, fault):
    openssl = wc.vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for target in wc.vm.ARCHES if arch == "all" else (arch,):
        for problem in FAULTS if fault == "all" else (fault,):
            print("PROBE", target, problem, flush=True)
            with tempfile.TemporaryDirectory(dir="build") as temporary:
                probe = overlay(target, problem, Path(temporary))
                wc.check(target, "WA", True, scenario=scenario(problem), test_overlay=probe)


def arguments(parser):
    parser.add_argument("arch", choices=(*wc.vm.ARCHES, "all"), nargs="?", default="all")
    parser.add_argument("--fault", choices=(*FAULTS, "all"), default="all")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    arguments(parser)
    args = parser.parse_args()
    run(args.arch, args.fault)
