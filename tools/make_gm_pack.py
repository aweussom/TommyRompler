# SPDX-License-Identifier: MIT
"""Makes the library that ships inside TommyRompler: the maps in library/ with every instrument they name, out of the
Discord SFZ GM Bank and VSCO 2 CE (both CC0/CC BY, fetched from their own repositories while building; nothing of them is in ours),
and FluidR3_GM (Frank Wen, MIT) for every GM instrument they lack, fetched from Debian's package if it is not beside them.

Usage: python tools/make_gm_pack.py <out folder>

- Each map's $NAME folder is copied as out/<NAME>/ (only what the map's instruments use, for VSCO; the whole bank for the GM bank,
  which the map uses all of), and the map is written to out/ with $NAME = <NAME>.
- WAV and AIFF become FLAC (lossless; about half the size), except a file with a loop in it (WAV "smpl", AIFF "MARK"): FLAC keeps
  no loop, so that file stays as it is. Float WAV stays too (FLAC has no float). The .sfz files are rewritten to the new names.
- A converted file at another rate is made 48 kHz here, once: the engine would otherwise do it at every load (seconds for a
  VSCO instrument, 2026-12-28). The offset= and end= of the regions that play it move with it. A file with a loop keeps its rate
  (a looped one is not resampled at load either). A 44.1 kHz host resamples back at load.
- Readmes and licence texts go along. Needs ffmpeg on the PATH.
- A map line whose SFZ is a placeholder (the Discord bank's unfinished instruments: only built-in sounds, a sine) is left out: the
  user heard sine blips for a guitar (2026-12-19). FluidR3_GM, read before, plays those addresses.
- A SoundFont ("x.sf2@bank/program") is copied whole.
"""
import hashlib
import io
import lzma
import tarfile
import urllib.request
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

for stream in (sys.stdout, sys.stderr):
    stream.reconfigure(encoding="utf-8", errors="replace")

ROOT = Path(__file__).resolve().parent.parent
LIBRARY = ROOT / "library"
AUDIO = {".wav", ".aif", ".aiff"}
KEEP = {".sfz", ".txt", ".md", ".flac", ".ogg", ".sf2"} | AUDIO
# FluidR3_GM, as Debian ships it: fetched when ext/fluidr3 is not there (a release build), checked against these
FLUID_DEB = "https://deb.debian.org/debian/pool/main/f/fluid-soundfont/fluid-soundfont-gm_3.1-6_all.deb"
FLUID_DEB_SHA256 = "9965fbcc6acee17d6f72b685d28c7f968ec64eba14645445b476d5c6cc2eee4c"
FLUID_SF2_SHA256 = "74594e8f4250680adf590507a306655a299935343583256f3b722c48a1bc1cb0"
ENTRY = re.compile(r"^(melodic|drums)\s+\S+\s+\S+\s+\S+\s+(.+?)\s*$")
SAMPLE = re.compile(r"sample\s*=\s*(.+?)(?=\s+[A-Za-z_][A-Za-z0-9_]*\s*=|\s*<|\s*$)", re.M)
INCLUDE = re.compile(r'#include\s+"([^"]+)"')


def looped(path: Path):
    """Whether a WAV or AIFF holds a loop (a WAV's "smpl" with loops, an AIFF's "INST" with a sustain loop), and whether its WAV data is
    float. Markers and an "INST" or "smpl" that loop nothing do not count."""
    data = path.read_bytes()
    big = data[:4] == b"FORM"
    loop, floating, at = False, False, 12
    while at + 8 <= len(data):
        cid = data[at:at + 4]
        size = struct.unpack(">I" if big else "<I", data[at + 4:at + 8])[0]
        if cid == b"fmt " and not big:
            tag = struct.unpack("<H", data[at + 8:at + 10])[0]
            if tag == 0xFFFE and size >= 40:  # extensible: the sub-format's first two bytes
                tag = struct.unpack("<H", data[at + 32:at + 34])[0]
            floating = tag == 3
        elif cid == b"smpl" and not big:
            loop = loop or struct.unpack("<I", data[at + 36:at + 40])[0] > 0
        elif cid == b"INST" and big:
            loop = loop or struct.unpack(">H", data[at + 16:at + 18])[0] != 0  # the sustain loop's play mode
        at += 8 + size + (size & 1)
    return loop, floating


def convertible(path: Path) -> bool:
    if path.suffix.lower() == ".flac":  # keeps no loop
        return True
    loop, floating = looped(path)
    return not floating and not loop


RATE = 48000  # the rate the hosts run at


def ffmpeg(args, src):
    r = subprocess.run(["ffmpeg", "-v", "error", "-y", *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        raise RuntimeError(f"ffmpeg: {src}: {r.stderr.strip()}")


def to_flac(src: Path, dst: Path) -> float:
    """Makes dst, at RATE; returns how many frames of it one frame of src became."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=sample_rate", "-of", "csv=p=0", str(src)],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
    rate = int(probe.stdout.strip() or RATE)
    out = ["-map_metadata", "-1", "-c:a", "flac", "-compression_level", "8", str(dst)]
    if rate == RATE:
        ffmpeg(["-i", str(src), *out], src)
        return 1.0
    try:  # soxr where ffmpeg has it, else its own resampler with a long filter
        ffmpeg(["-i", str(src), "-af", f"aresample={RATE}:resampler=soxr:precision=28", *out], src)
    except RuntimeError:
        ffmpeg(["-i", str(src), "-af", f"aresample={RATE}:filter_size=64:cutoff=0.97", *out], src)
    return RATE / rate


HEADER = re.compile(r"(<\w+>)")
FRAMES = re.compile(r"(?<![A-Za-z0-9_])(offset|end)(\s*=\s*)(\d+)")
NAMED = re.compile(r"(?<![A-Za-z0-9_])default_path\s*=\s*(.*?)(?=\s+[A-Za-z_][A-Za-z0-9_]*\s*=|\s*<|\s*$)", re.M)


def move_frames(text: str, folder: Path, ratios: dict) -> str:
    """offset= and end= are counted in the file's frames: moved with a resampled sample. A region's own, or its group's."""
    parts = HEADER.split(text)  # [before, header, body, header, body, ...]
    default, group, of_group = "", None, {}
    ratio_of = {}
    for i in range(1, len(parts), 2):
        header, body = parts[i], re.sub(r"//.*", "", parts[i + 1])
        if m := NAMED.search(body):
            default = m.group(1).strip().replace("\\", "/")
        sample = SAMPLE.search(body)
        ratio = ratios.get(str((folder / default / sample.group(1).strip().replace("\\", "/")).resolve()).lower(), 1.0) if sample else None
        if header == "<group>":
            group, of_group = i, {"sample": ratio}
        elif header == "<region>":
            r = ratio if ratio is not None else of_group.get("sample") or 1.0
            ratio_of[i] = r
            if group is not None and FRAMES.search(parts[group + 1]):
                if ratio_of.setdefault(group, r) != r:
                    sys.exit(f"{folder}: a group's offset or end over samples of different rates")
    for i, r in ratio_of.items():
        if r != 1.0:
            parts[i + 1] = FRAMES.sub(lambda m: m[1] + m[2] + str(round((int(m[3]) + (m[1] == "end")) * r) - (m[1] == "end")), parts[i + 1])
    return "".join(parts)


def used_files(sfz: Path, base: Path, seen: set):
    """The files one instrument reads: itself, its #includes, its samples (default_path taken into account, as the engine does)."""
    if sfz in seen or not sfz.exists():
        return
    seen.add(sfz)
    text = re.sub(r"//.*", "", sfz.read_text(encoding="utf-8", errors="replace"))
    for inc in INCLUDE.findall(text):
        used_files((base / inc.replace("\\", "/")).resolve(), base, seen)
    default = ""
    for m in re.finditer(r"default_path\s*=\s*(.*?)(?=\s+[A-Za-z_][A-Za-z0-9_]*\s*=|\s*<|\s*$)|" + SAMPLE.pattern, text, re.M):
        if m.group(0).lstrip().startswith("default_path"):
            default = (m.group(1) or "").replace("\\", "/")
            continue
        name = m.group(2).strip().replace("\\", "/")
        if name.startswith("*"):  # *sine and the like: made, not read
            continue
        seen.add((base / default / name).resolve())


def placeholder(sfz: Path) -> bool:
    """Whether an SFZ plays only built-in sounds (sample=*sine and the like): the Discord bank's instruments not made yet."""
    if not sfz.exists() or sfz.suffix.lower() != ".sfz":
        return False
    names = [m.strip() for m in SAMPLE.findall(re.sub(r"//.*", "", sfz.read_text(encoding="utf-8", errors="replace")))]
    return all(n.startswith("*") for n in names)


def fetch_fluid(folder: Path):
    """FluidR3_GM.sf2 with its licence and readme, out of Debian's fluid-soundfont-gm package (an ar archive with a data.tar.xz)."""
    print(f"fetching {FLUID_DEB}")
    data = urllib.request.urlopen(FLUID_DEB, timeout=300).read()
    if hashlib.sha256(data).hexdigest() != FLUID_DEB_SHA256:
        sys.exit("FluidR3_GM: the package is not the one expected")
    at, files = 8, {}
    while at < len(data):
        name, size = data[at:at + 16].decode().strip(), int(data[at + 48:at + 58])
        body = data[at + 60:at + 60 + size]
        at += 60 + size + (size & 1)
        if name.startswith("data.tar"):
            with tarfile.open(fileobj=io.BytesIO(body)) as tar:
                for m in tar.getmembers():
                    base = m.name.rsplit("/", 1)[-1]
                    if m.isfile() and base in ("FluidR3_GM.sf2", "copyright", "README"):
                        files[base] = tar.extractfile(m).read()
    if hashlib.sha256(files.get("FluidR3_GM.sf2", b"")).hexdigest() != FLUID_SF2_SHA256:
        sys.exit("FluidR3_GM: the SoundFont is not the one expected")
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "FluidR3_GM.sf2").write_bytes(files["FluidR3_GM.sf2"])
    (folder / "COPYING.txt").write_bytes(files["copyright"])
    (folder / "README.txt").write_bytes(files["README"])


def regions(sfz: Path):
    """The regions of an SFZ, each with its group's opcodes under its own: [{opcode: value}]. Headers other than group and region
    (control, global) are not used by the GM kit."""
    text = re.sub(r"//.*", "", sfz.read_text(encoding="utf-8", errors="replace"))
    out, group, current = [], {}, None
    for token in re.finditer(r"<(\w+)>|([A-Za-z_][A-Za-z0-9_]*)\s*=\s*(.*?)(?=\s+[A-Za-z_][A-Za-z0-9_]*\s*=|\s*<|\s*$)", text, re.M):
        if token[1]:
            if token[1] == "group":
                group, current = {}, None
            elif token[1] == "region":
                current = dict(group)
                out.append(current)
            else:
                current = None
            continue
        (current if current is not None else group)[token[2]] = token[3].strip()
    return out


def gm_kits(out: Path) -> int:
    """One drum kit for each keyboard kit address in docs/kit-keys.tsv, made of the GM kit's own regions: each key plays its GM
    stand-in (same or near), as it sounds on the GM key; a key with none is left out. Written beside the GM kit, with a map."""
    table = ROOT / "docs" / "kit-keys.tsv"
    gm = out / "GM" / "Drums" / "001-Standard Kit.sfz"
    if not table.exists() or not gm.exists():
        return 0
    source = regions(gm)

    def num(value):  # the digits it starts with: the GM kit has "hikey=72offset=320" on one line
        return int(re.match(r"-?\d+", value)[0])

    def covers(r, key):
        if "key" in r:
            return num(r["key"]) == key
        return num(r.get("lokey", "0")) <= key <= num(r.get("hikey", "127"))

    kits = {}
    for line in table.read_text(encoding="utf-8").splitlines()[1:]:
        msb, lsb, program, name, key, keyname, _, _, gm_key, grade, _ = line.split("\t")
        low = keyname.lower()
        # brushes: no GM kit has them. A sweep or swirl played as a snare hit is wrong on every beat (the user, 2026-12-19: "alt for
        # mye skarptromme"): left out. A brush stroke becomes the snare well under a stick's level.
        if re.search(r"swirl|sweep", low):
            continue
        if gm_key and grade in ("same", "near"):
            kits.setdefault((int(msb), int(lsb), int(program), name), {})[int(key)] = (int(gm_key), -10.0 if "brush" in low else 0.0)
    lines = ["# A GM stand-in for every drum kit the arranger styles use, at the kit's own bank and program: each key plays the GM",
             "# kit's sound for it (docs/kit-keys.tsv). Written by tools/make_gm_pack.py. A sampled kit at the same address, read later, wins.",
             "$GM = GM", ""]
    for (msb, lsb, program, name), keys in sorted(kits.items()):
        title = f"{msb:03}-{lsb:03}-{program:03} {name or 'Kit'}"
        body = [f"// {title}: the GM kit's sounds on this kit's keys (TommyRompler's GM set)"]
        for key, (gm_key, trim) in sorted(keys.items()):
            for r in source:
                if not covers(r, gm_key):
                    continue
                center = num(r.get("pitch_keycenter", r.get("key", "60")))
                opcodes = {k: v for k, v in r.items() if k not in ("key", "lokey", "hikey", "pitch_keycenter")}
                # the same pitch as on the GM key: the centre moves with the key
                opcodes = {"key": str(key), "pitch_keycenter": str(key - (gm_key - center)), **opcodes}
                if trim:
                    opcodes["volume"] = f"{float(re.match(r'-?[\d.]+', opcodes.get('volume', '0'))[0]) + trim:g}"
                body.append("<region> " + " ".join(f"{k}={v}" for k, v in opcodes.items() if k != "sample") + f" sample={opcodes['sample']}")
        (gm.parent / f"Kit {title}.sfz").write_text("\n".join(body) + "\n", encoding="utf-8", newline="\n")
        lines.append(f"drums {msb} {lsb} {program}\t$GM/Drums/Kit {title}.sfz")
        lines.append(f"label {msb} {lsb} {program}\tDrum Kit\tGM stand-in\t{name or title}")
    (out / "gm-kits.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return len(kits)


def main():
    out = Path(sys.argv[1]).resolve()
    for attempt in range(10):  # a virus scanner may hold a file just written for a moment
        try:
            if out.exists():
                shutil.rmtree(out)
            out.mkdir(parents=True)
            break
        except OSError:
            if attempt == 9:
                raise
            time.sleep(1)
    jobs, copies, converted, dropped = [], [], {}, 0
    for tsv in sorted(LIBRARY.glob("*.tsv")):
        lines = tsv.read_text(encoding="utf-8").splitlines()
        folders, kept, instruments = {}, [], []
        for line in lines:
            if line.startswith("$") and "=" in line:
                name, value = (s.strip() for s in line.split("=", 1))
                folders[name] = (tsv.parent / value).resolve()
                kept.append(f"{name} = {name[1:]}")
                continue
            m = ENTRY.match(line.split("#", 1)[0])
            if m:
                path = m.group(2).split("@", 1)[0]  # a SoundFont's preset: the file
                for name, folder in folders.items():
                    if path.startswith(name + "/"):
                        if name == "$FLUID" and not folder.is_dir():
                            fetch_fluid(folder)
                        if placeholder(folder / path[len(name) + 1:]):
                            dropped += 1
                            break
                        instruments.append((name, folder / path[len(name) + 1:]))
                else:
                    kept.append(line)
                continue
            kept.append(line)
        for name, folder in folders.items():
            if not folder.is_dir():
                sys.exit(f"{tsv.name}: {name} is not at {folder}")
            target = out / name[1:]
            files = set()
            for n, sfz in instruments:
                if n == name and sfz.suffix.lower() == ".sf2":
                    files.add(sfz.resolve())
                elif n == name:
                    used_files(sfz.resolve(), sfz.resolve().parent, files)
            if len(files) > 0.8 * sum(1 for f in folder.rglob("*") if f.suffix.lower() in KEEP):  # nearly all: take the whole folder
                files = {f.resolve() for f in folder.rglob("*") if f.is_file() and ".git" not in f.parts and f.suffix.lower() in KEEP}
            # readmes and licences: at the top, and beside the files taken (not from folders nothing is taken from: the release
            # fetches only the folders in use, and the library must come out the same there)
            beside = {folder.resolve()} | {f.parent for f in files}
            files |= {f.resolve() for f in folder.rglob("*") if f.is_file() and ".git" not in f.parts and f.resolve().parent in beside
                      and (f.suffix.lower() in {".txt", ".md"} or f.stem.upper().startswith(("LICENSE", "LICENCE", "README")))}
            missing = [f for f in files if not f.exists()]
            if missing:
                sys.exit(f"{tsv.name}: {len(missing)} files named but not there, e.g. {missing[0]}")
            for f in sorted(files):
                rel = f.relative_to(folder)
                if f.suffix.lower() in AUDIO | {".flac"} and convertible(f):
                    dst = (target / rel).with_suffix(".flac")
                    jobs.append((f, dst))
                    converted[f.name.lower()] = dst.name
                else:
                    copies.append((f, target / rel))
        (out / tsv.name).write_text("\n".join(kept) + "\n", encoding="utf-8", newline="\n")
    for src, dst in copies:
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        ratios = {str(j[1].resolve()).lower(): r for j, r in zip(jobs, pool.map(lambda j: to_flac(*j), jobs))}
    # the instruments name the new files: each converted file's name, matched without regard to case, as Windows finds files
    names = sorted(converted, key=len, reverse=True)
    pattern = re.compile("|".join(re.escape(n) for n in names), re.I) if names else None
    for sfz in out.rglob("*.sfz"):
        text = sfz.read_text(encoding="utf-8", errors="replace")
        if pattern:
            text = pattern.sub(lambda m: converted[m.group(0).lower()], text)
        text = move_frames(text, sfz.parent, ratios)
        sfz.write_text(text, encoding="utf-8", newline="")
    kits = gm_kits(out)
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    print(f"{out}: {sum(r != 1.0 for r in ratios.values())} made {RATE} Hz, {len(jobs)} to FLAC, {len(copies)} copied, {kits} keyboard kits from the GM kit, "
          f"{dropped} placeholder lines left out, {size / 2**20:.0f} MB")


if __name__ == "__main__":
    main()
