# SPDX-License-Identifier: MIT
# Which insertion (DSP) effects the factory styles put on electric guitar parts. Reads each style's SMF tracks in order: bank and
# program per channel, and XG insertion blocks (43 1n 4C 03 nn 00 = type MSB LSB, 4C 03 nn 0C = part). At each insertion assignment
# the part's current voice is looked up; an E.Guitar voice counts.
import sys, collections, struct, json
from pathlib import Path
for s in (sys.stdout, sys.stderr): s.reconfigure(encoding="utf-8", errors="replace")
ROOT = Path("C:/devel/aweussom/python/i-want-yamaha-for-korg/yamaha-styles")
FOLDERS = ["Genos", "Genos2", "Tyros5", "Tyros4-original", "PSR-SX900", "PSR-SX920", "PSR-S970", "PSR-S975", "PSR-A5000"]
labels = {}
for l in open("C:/Users/wossn/AppData/Roaming/TommyRompler/labels/genos103.tsv", encoding="utf-8"):
    if l.startswith("label "):
        a, cat, typ, name = l.rstrip("\n").split("\t")
        m, ls, p = map(int, a.split()[1:4]); labels[(m, ls, p)] = (cat, name)
sampled = {tuple(int(x) for x in d.name.split("-")[:3]) for d in Path("D:/devel/kompeaze-instrumenter").iterdir() if d.is_dir() and d.name[:3].isdigit()}

def tracks(b):
    i = b.find(b"MThd")
    if i < 0: return
    i += 8 + struct.unpack(">I", b[i+4:i+8])[0]
    while b[i:i+4] == b"MTrk":
        n = struct.unpack(">I", b[i+4:i+8])[0]; yield b[i+8:i+8+n]; i += 8 + n
def events(t):
    i = 0; run = 0
    def vlq():
        nonlocal i
        v = 0
        while True:
            c = t[i]; i += 1; v = v << 7 | c & 127
            if c < 128: return v
    while i < len(t):
        vlq()
        st = t[i]
        if st == 0xFF:
            i += 2; n = vlq(); i += n; continue
        if st in (0xF0, 0xF7):
            i += 1; n = vlq(); yield ("sx", t[i:i+n]); i += n; continue
        if st & 0x80: run = st; i += 1
        st = run; k = 1 if st & 0xF0 in (0xC0, 0xD0) else 2
        yield ("ch", bytes([st]) + t[i:i+k]); i += k

use = collections.Counter(); per_voice = collections.defaultdict(collections.Counter); styles_fx = collections.defaultdict(set)
eg_parts = 0; eg_parts_fx = 0; styles = 0
for folder in FOLDERS:
    for f in (ROOT / folder).rglob("*"):
        if not f.is_file(): continue
        b = f.read_bytes()
        if b"MThd" not in b[:64]: continue
        styles += 1
        bank = collections.defaultdict(lambda: [0, 0, 0]); blk = collections.defaultdict(lambda: [0, 0]); seen = set(); eg_seen = set()
        for t in tracks(b):
            try:
                for kind, d in events(t):
                    if kind == "ch":
                        c = d[0] & 15
                        if d[0] & 0xF0 == 0xB0 and d[1] == 0: bank[c][0] = d[2]
                        elif d[0] & 0xF0 == 0xB0 and d[1] == 32: bank[c][1] = d[2]
                        elif d[0] & 0xF0 == 0xC0:
                            bank[c][2] = d[1]; v = labels.get(tuple(bank[c]))
                            if v and v[0] == "E.Guitar": eg_seen.add((c, tuple(bank[c])))
                    elif len(d) >= 7 and d[0] == 0x43 and d[1] & 0xF0 == 0x10 and d[2] == 0x4C and d[3] == 0x03:
                        nn, al = d[4], d[5]
                        if al == 0x00 and len(d) >= 8: blk[nn] = [d[6], d[7]]
                        elif al == 0x0C:
                            part = d[6] & 15
                            if d[6] > 15: continue
                            addr = tuple(bank[part]); v = labels.get(addr)
                            if v and v[0] == "E.Guitar":
                                key = (part, addr, tuple(blk[nn]))
                                if key in seen: continue
                                seen.add(key); code = f"{blk[nn][0]}/{blk[nn][1]}"
                                use[code] += 1; per_voice[(addr, v[1])][code] += 1; styles_fx[code].add(f"{folder}/{f.stem}")
            except IndexError:
                pass
        eg_parts += len(eg_seen); eg_parts_fx += len({(p, a) for p, a, _ in seen})
json.dump({"use": use, "styles": {k: len(v) for k, v in styles_fx.items()}, "voices": {f"{a[0]}/{a[1]}/{a[2]} {n}": dict(c) for (a, n), c in per_voice.items()},
           "sampled": [f"{a[0]}/{a[1]}/{a[2]}" for (a, n) in per_voice if a in sampled]}, open("gtrfx.json", "w", encoding="utf-8"), indent=1)
print("styles", styles, "| E.Guitar parts", eg_parts, "| of them with an insertion effect", eg_parts_fx)
for code, n in use.most_common(40): print(f"{code:8s} {n:6d} parts  {len(styles_fx[code]):5d} styles")
print("voices with fx:", len(per_voice), "| sampled among them:", sum(a in sampled for a, _ in per_voice))
