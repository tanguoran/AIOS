"""Exercise calculator.press through a real WebView and Core. No external model or disk."""
import time

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, patch, write
from system_objects_test import wait

# The reference column is static test content. The other column is the
# actual projection from Core. Compare the text pixels, not just revisions.
KEYS = ["7", "8", "9", "×", "4", "5", "6", "-", "1", "2", "3", "+", "clear", "0", "backspace", "="]
HTML = """<section>
<div><output data-bind="calculator.expression" data-target="q"></output><span>42</span>
<output data-bind="calculator.result" data-target="q"></output><span>8</span></div>
<nav>""" + "".join(f'<button data-action="calculator.press" data-target="q" data-key="{key}">{key}</button>'
                    for key in KEYS) + "</nav></section>"
CSS = """section{min-height:100vh;padding:24px 8px 8px;color:white;background:#0e1a2c}
div{display:grid;grid-template-columns:128px 128px}
span,output{display:block;background:#0e1a2c;color:#fff;font:24px/40px sans-serif;text-align:center;height:40px}
nav{display:grid;grid-template-columns:repeat(4,64px)}
button{background:#263958;color:white;border-radius:12px;height:48px;margin:2px;border:none;font-size:14px}
button:last-child{background:#2962dd}"""


def exercise(ask, run, monitor, serial):
    def create(cards, board, names, replies):
        if len(replies)<2:
            # A forged expression as a key and a key bound to nowhere must
            # leave the entire candidate uncommitted, including its object.
            if replies:
                require(not cards and replies[-1].get("error")=="invalid_html_binding"
                        and names=={"canvas_web_apply"}, "Invalid key was committed or disclosed new tools")
            bad = HTML.replace('data-key="7"', 'data-key="7*6"') if not replies else HTML.replace(
                'data-target="q" data-key="7"', 'data-target="other" data-key="7"')
            return write(dict(make("Pad", bad, CSS, 38), data=[dict(id="q",kind="calculator",value="")]))
        if len(replies)==2:
            require(not cards and replies[-1].get("error")=="invalid_html_binding", "Bad field was accepted")
            return write(dict(make("Pad", HTML, CSS, 38),data=[dict(id="q",kind="calculator",value="")]))
        require(replies[-1]["verified"] and len(cards)==1, "Valid keypad did not render")
    def discover(cards, board, names, replies):
        if not replies:
            return "aios_retrieve", {"query":"calculator keypad buttons"}
        require(any(row["source"]=="widget.keypad" and "calculator.press" in row["text"]
                    for row in replies[0]["results"]), "No matching keypad binding guide")
    ask("How can a calculator keypad work", discover)
    cards = ask("Give me a button type of calculator", create)
    require("calculator.press" in cards["Pad"]["user_actions"], "Model cannot discover press")
    box = cards["Pad"]["bounds"]
    def revision(command, guest, n):
        return wait(command,guest,lambda d:len(d["cards"])==1 and d["cards"][0][4] and
                    d["cards"][0][11]==n, "Wrong calculator revision "+str(n), 15)["cards"][0]

    def enter(guest, key):
        i = KEYS.index(key)
        guest.click(box[0]*8+40+64*(i%4), box[1]*8+128+48*(i//4))

    def display(guest, reference):
        x,y = box[:2]
        until = time.monotonic()+8
        while True:
            rgb = wc.frame(guest)
            def region(col,row):
                return wc.ctx.window_pixels(guest,rgb,(x+1+16*col,y+3+5*row,16,5))
            expected = region(1,reference)
            if expected.count(b"\xff\xff\xff")>8 and region(0,0)==region(0,1)==expected:
                return
            if time.monotonic()>=until:
                wc.capture(guest,"failed-keypad")
                raise RuntimeError("No matching calculator result on screen")
            time.sleep(.15)

    revision(run,monitor,1)
    for key in ("7","×","6","="):
        enter(monitor,key)
    revision(run,monitor,5)
    display(monitor,0)
    wc.capture(monitor,"keypad-equals")
    def restyle(cards, board, names, replies):
        if not replies:
            return write(patch(cards["Pad"],css=CSS.replace("#263958","#155155")))
        require(replies[-1]["verified"], "Cannot restyle keypad")
    ask("Make the keys teal", restyle)
    revision(run,monitor,5)
    display(monitor,0)
    run("ai orbit status", "actions=0", "document=0")
    print("PASS illegal key and field rollback, rapid 7 × 6 = 42, matching live text and no replay",flush=True)

    def restart(command, guest, serial, rows):
        display(guest,0)
        enter(guest,"8")
        revision(command,guest,6)
        display(guest,1)
        print("PASS offline restored result, pressing 8 after equals starts a fresh expression",flush=True)
    return restart


if __name__=="__main__":
    wc.main(exercise)
