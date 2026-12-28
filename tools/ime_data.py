"""Compile offline, read-only phonetic indexes for both guest architectures.

Download only the data and notices named in the lock. No upstream scripts or
schema commands are loaded. A build with populated caches needs no network.
"""
from pathlib import Path
import concurrent.futures
import hashlib
import math
import os
import struct
import subprocess
import sys
import tempfile
import unicodedata

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / ".cache/input"
LOCK = Path(__file__).with_name("ime-data.lock")


def locked():
    def get(line):
        expected, name, url = line.split()
        assert Path(name).name == name and url.startswith("https://raw.githubusercontent.com/")
        path = CACHE / name
        if not path.exists():
            with tempfile.TemporaryDirectory(dir=CACHE) as directory:
                new = Path(directory) / name
                subprocess.run(["curl.exe" if os.name == "nt" else "curl",
                                "--proto", "=https", "-fsSL", "--connect-timeout", "15",
                                "--retry", "3", "-o", str(new), url], check=True)
                if hashlib.sha256(new.read_bytes()).hexdigest() != expected:
                    raise ValueError("Unexpected IME download: " + name)
                new.replace(path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError("Corrupt IME data: " + name)
        return name, path

    CACHE.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as workers:
        return dict(workers.map(get, LOCK.read_text(encoding="ascii").splitlines()))


def coverage():
    chars = set()
    for codec, rows in (("gb2312", [161, 163, *range(176, 248)]),
                        ("euc_jp", [161, 162, 164, 165, *range(176, 245)])):
        chars.update(bytes([a, b]).decode(codec, "ignore")
                     for a in rows for b in range(161, 255))
    chars.update(chr(c) for c in range(0x3041, 0x3100))
    chars.update("（）【】「」『』《》、。“”！？：；…ー・〜￥")
    chars.discard("")
    return chars


# High-frequency desktop terms absent or uncommon in the old Simplified
# Chinese mobile dictionary. These are readings, never task/intent matches.
EXTRA = """
wei xin 微信
wang ye 网页
bai ban 白板
liu lan qi 浏览器
shi zhong 时钟
an jian 按键
ji suan qi 计算器
she zhi 设置
ji shi qi 计时器
ying yong 应用
bei wang lu 备忘录
shu ru fa 输入法
ri cheng 日程
jian tie ban 剪贴板
jian qie 剪切
zhan tie 粘贴
qia pian 卡片
pin yin 拼音
yun duan 云端
zhong wen 中文
ri yu 日语
ri wen 日文
ying wen 英文
jian pan 键盘
jing yin 静音
deng lu 登录
ruan jian 软件
wan an 晚安
ming tian 明天
tian qi 天气
huan ying 欢迎
ren gong zhi neng 人工智能
""".strip()


def entries(files, chars):
    # Cost units are shared within a language. Smaller costs win.
    for row in files["pinyin_simp.dict.yaml"].read_text(encoding="utf-8").splitlines():
        fields = row.split("\t")
        if len(fields) != 3:
            continue
        word, spelling, weight = fields
        key = spelling.replace(" ", "").replace("ü", "v")
        if not key.isascii() or not key.isalpha() or not set(word) <= chars:
            continue
        cost = max(400, round(500 * math.log(150000000 / (1 + int(weight)))))
        yield "z" + key, word, cost
        # Explicit separators can disambiguate e.g. xi'an vs xian.
        syllables = spelling.replace("ü", "v").split()
        if len(syllables) > 1:
            # Keep initials in a separate index so a valid full spelling
            # always wins, e.g. shi must still offer 是 first.
            if all(syllables):
                yield 'a' + ''.join(s[0] for s in syllables), word, cost
            separated = syllables[0] + "".join(("'" if s[:1] in "aoe" else "") + s
                                              for s in syllables[1:])
            if separated != key:
                yield "z" + separated, word, cost
    for row in EXTRA.splitlines():
        spelling, word = row.rsplit(" ", 1)
        yield "z" + spelling.replace(" ", ""), word, 3530
        yield 'a' + ''.join(s[0] for s in spelling.split()), word, 5200
    for i in range(10):
        with files[f"dictionary{i:02}.txt"].open(encoding="utf-8") as f:
            for row in f:
                values = row.rstrip("\n").split("\t")
                if len(values) != 5:
                    continue
                kana, left, _, cost, word = values
                # Retain frequent unchanged kana and katakana. Without them,
                # segmentation can force ordinary loans into spurious kanji.
                if ((len(kana) > 4 and int(cost) > 7600) or
                        (left in ("1851", "1922", "1923") and int(cost) > 6250)):
                    continue
                # Keep common CJK and kana forms. Skip names containing
                # unrenderable glyphs, rich syntax and very long sequences.
                if not 1 <= len(kana) <= 18 or not 1 <= len(word) <= 18:
                    continue
                if not all("ぁ" <= c <= "ゖ" or c == "ー" for c in kana):
                    continue
                if not set(word) <= chars or not word.isprintable():
                    continue
                rank = int(cost)
                if word == kana:
                    if len(kana) < 2 or rank > 4400:
                        continue
                    # Enter already accepts the literal reading. On conversion
                    # let a common kanji beat short phonetic variants.
                    if len(kana) <= 4:
                        rank = max(4500, rank + 1300)
                if all("ァ" <= c <= "ヶ" or c == "ー" for c in word):
                    if len(kana) < 2 or rank > 5900:
                        continue
                    rank = max(rank, 2200)
                yield "j" + kana, word, max(900, min(22000, rank + (2100 if len(kana) == 1 else 500)))
    # Common readings for particles, auxiliaries and greetings. The compact
    # runtime uses unigram costs instead of Mozc's POS connection matrix.
    for row in ("こんにちは こんばんは おはよう ありがとう ございます すみません ください "
                "です ます でした ました ですか ません します したい から まで そして "
                "ここ これ それ では また よろしく").split():
        yield "j" + row, row, 1200
    for kana in "はのをもにがでとへやよねか":
        yield "j" + kana, kana, 1200
    for kana, text in (("ひらがな", "ひらがな"), ("かたかな", "カタカナ"),
                       ("こんにちわ", "こんにちは"), ("こんばんわ", "こんばんは"),
                       ("すし", "寿司"), ("きょう", "今日"), ("とうきょう", "東京"), ("にほん", "日本"),
                       ("かんじ", "漢字"), ("にほんご", "日本語"), ("わたし", "私"),
                       ("せかい", "世界"), ("じかん", "時間"), ("じしょ", "辞書"),
                       ("へんかん", "変換"), ("にゅうりょく", "入力")):
        yield "j" + kana, text, 1700


def compile_data(out):
    out.mkdir(parents=True, exist_ok=True)
    sig = hashlib.sha256(Path(__file__).read_bytes() + LOCK.read_bytes() +
                         unicodedata.unidata_version.encode()).hexdigest()
    stamp = out / "ime.hash"
    names = ("ime.bin", "INPUT-NOTICES.txt", "han.txt")
    if stamp.exists() and stamp.read_text() == sig and all((out / n).is_file() for n in names):
        return
    files = locked()
    chars = coverage()
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        stage = Path(tmp)
        (stage / "han.txt").write_bytes("".join(sorted(chars)).encode("utf-8"))
        with (stage / "INPUT-NOTICES.txt").open("wb") as f:
            f.write(b"AIOS offline input data. Upstream dictionaries filtered, reweighted, supplemented and indexed.\n")
            origin = files["pinyin_simp.dict.yaml"].read_bytes().partition(b"---")[0]
            f.write(origin + b"\n")
            f.write(LOCK.read_bytes())
            for name in ("Rime.LICENSE", "Mozc.LICENSE", "Mozc.README"):
                f.write(("\n\n" + name + "\n").encode("ascii") + files[name].read_bytes())
        best = {}
        for key, value, cost in entries(files, chars):
            pair = key, value
            if cost < best.get(pair, 65535):
                best[pair] = cost
        records = bytearray()
        offsets = bytearray()
        n = dict(j=0, z=0, a=0)
        limits = {'z': 128, 'j': 48, 'a': 16}
        previous, rank = "", 0
        for (key, value), cost in sorted(best.items(), key=lambda kv: (kv[0][0], kv[1], kv[0][1])):
            rank = rank + 1 if previous == key else 0
            previous = key
            if rank >= limits[key[0]]:
                continue
            k, v = key.encode(), value.encode()
            if len(k) > 96 or len(v) > 96:
                continue
            offsets.extend(struct.pack("<I", len(records)))
            records.extend(struct.pack("<HBB", cost, len(k), len(v)) + k + v)
            n[key[0]] += 1
        if n["j"] < 50000 or n["z"] < 30000:
            raise ValueError("Input dictionary is incomplete")
        with (stage / "ime.bin").open("wb") as f:
            f.write(b"AIOSIME1" + struct.pack("<I", len(offsets) // 4))
            f.write(offsets)
            f.write(records)
        for name in names:
            (stage / name).replace(out / name)
        stamp.write_text(sig, encoding="ascii")
        print("IME", n, len(records) + len(offsets) + 12, "bytes", len(chars), "glyphs", flush=True)


if __name__ == "__main__":
    compile_data(Path(sys.argv[1]))
