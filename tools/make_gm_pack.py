# SPDX-License-Identifier: MIT
"""Makes the library that ships inside TommyRompler: the maps in library/ with every instrument they name, out of the
Discord SFZ GM Bank and VSCO 2 CE (both CC0/CC BY, fetched from their own repositories while building; nothing of them is in ours).

Usage: python tools/make_gm_pack.py <out folder>

- Each map's $NAME folder is copied as out/<NAME>/ (only what the map's instruments use, for VSCO; the whole bank for the GM bank,
  which the map uses all of), and the map is written to out/ with $NAME = <NAME>.
- WAV and AIFF become FLAC (lossless; about half the size), except a file with a loop in it (WAV "smpl", AIFF "MARK"): FLAC keeps
  no loop, so that file stays as it is. Float WAV stays too (FLAC has no float). The .sfz files are rewritten to the new names.
- Readmes and licence texts go along. Needs ffmpeg on the PATH.
"""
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
KEEP = {".sfz", ".txt", ".md", ".flac", ".ogg"} | AUDIO
ENTRY = re.compile(r"^(melodic|drums)\s+\S+\s+\S+\s+\S+\s+(.+?)\s*$")
SAMPLE = re.compile(r"sample\s*=\s*(.+?)(?=\s+[A-Za-z_][A-Za-z0-9_]*\s*=|\s*<|\s*$)", re.M)
INCLUDE = re.compile(r'#include\s+"([^"]+)"')


def chunks(path: Path):
    """The chunk ids of a RIFF/WAV or FORM/AIFF file, and whether its WAV data is float."""
    data = path.read_bytes()
    big = data[:4] == b"FORM"
    ids, floating, at = [], False, 12
    while at + 8 <= len(data):
        cid = data[at:at + 4]
        size = struct.unpack(">I" if big else "<I", data[at + 4:at + 8])[0]
        ids.append(cid)
        if cid == b"fmt " and not big:
            tag = struct.unpack("<H", data[at + 8:at + 10])[0]
            if tag == 0xFFFE and size >= 40:  # extensible: the sub-format's first two bytes
                tag = struct.unpack("<H", data[at + 32:at + 34])[0]
            floating = tag == 3
        at += 8 + size + (size & 1)
    return ids, floating


def convertible(path: Path) -> bool:
    ids, floating = chunks(path)
    return not floating and b"smpl" not in ids and b"MARK" not in ids and b"INST" not in ids


def to_flac(src: Path, dst: Path):
    dst.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(src), "-map_metadata", "-1", "-c:a", "flac", "-compression_level", "8", str(dst)],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        raise RuntimeError(f"ffmpeg: {src}: {r.stderr.strip()}")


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
    jobs, copies, converted = [], [], {}
    for tsv in sorted(LIBRARY.glob("*.tsv")):
        lines = tsv.read_text(encoding="utf-8").splitlines()
        folders, kept, instruments = {}, [], []
        for line in lines:
            if line.startswith("$") and "=" in line:
                name, value = (s.strip() for s in line.split("=", 1))
                folders[name] = (tsv.parent / value).resolve()
                kept.append(f"{name} = {name[1:]}")
                continue
            kept.append(line)
            m = ENTRY.match(line.split("#", 1)[0])
            if m:
                path = m.group(2)
                for name, folder in folders.items():
                    if path.startswith(name + "/"):
                        instruments.append((name, folder / path[len(name) + 1:]))
        for name, folder in folders.items():
            if not folder.is_dir():
                sys.exit(f"{tsv.name}: {name} is not at {folder}")
            target = out / name[1:]
            files = set()
            for n, sfz in instruments:
                if n == name:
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
                if f.suffix.lower() in AUDIO and convertible(f):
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
        list(pool.map(lambda j: to_flac(*j), jobs))
    # the instruments name the new files: each converted file's name, matched without regard to case, as Windows finds files
    names = sorted(converted, key=len, reverse=True)
    pattern = re.compile("|".join(re.escape(n) for n in names), re.I) if names else None
    for sfz in out.rglob("*.sfz"):
        text = sfz.read_text(encoding="utf-8", errors="replace")
        if pattern:
            text = pattern.sub(lambda m: converted[m.group(0).lower()], text)
        sfz.write_text(text, encoding="utf-8", newline="")
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    print(f"{out}: {len(jobs)} to FLAC, {len(copies)} copied, {size / 2**20:.0f} MB")


if __name__ == "__main__":
    main()
