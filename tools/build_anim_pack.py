#!/usr/bin/env python3
"""
ShadesData Animation Library Pack (anims.spack)

Compiles ragetools/vi-data clips/<folder>.json (dictionary -> clip list) into a compact
UTF-8 text pack read by src/data/anim_library.cpp:

    #SHADES_SPACK_V1\tANIMS
    <flag><dict>\t<clip>|<seconds>\t<clip>|<seconds>...      (one line per dictionary)

flag: 'I' = in-game, 'M' = megadictionary, 'C' = cinematic (cutscene; may need a matching ped)
Prop/level animations (clips/levels) are skipped: they are not ped animations.

Usage: python -I build_anim_pack.py <vi-data checkout> [out_dir]
"""

import glob
import json
import os
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.normpath(os.path.join(SCRIPT_DIR, "..", "..", "ScriptHookVI_v1.0_Public_Release", "scripts", "ShadesData"))

FOLDERS = [("anim/ingame", "I"), ("anim/megadictionaries", "M"), ("anim/cinematic", "C")]


def clean(s: str) -> str:
    return str(s).replace("\t", " ").replace("\r", " ").replace("\n", " ").replace("|", " ").strip().lower()


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    src = sys.argv[1]
    out_dir = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_OUT
    lines = ["#SHADES_SPACK_V1\tANIMS"]
    seen = set()
    n_dicts = n_clips = 0
    for folder, flag in FOLDERS:
        files = sorted(glob.glob(os.path.join(src, "clips", folder, "**", "*.json"), recursive=True))
        for f in files:
            with open(f, "r", encoding="utf-8") as fh:
                data = json.load(fh)
            for dict_name in sorted(data.keys()):
                d = clean(dict_name)
                if not d or d in seen:
                    continue
                clips = []
                for c in data[dict_name] or []:
                    name = clean(c.get("name", ""))
                    if not name:
                        continue
                    dur = c.get("duration") or 0
                    try:
                        dur = float(dur)
                    except (TypeError, ValueError):
                        dur = 0.0
                    clips.append(f"{name}|{round(dur, 2):g}")
                if not clips:
                    continue
                seen.add(d)
                lines.append(flag + d + "\t" + "\t".join(sorted(set(clips))))
                n_dicts += 1
                n_clips += len(clips)
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, "anims.spack")
    with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(lines) + "\n")
    print(f"[anims.spack] {os.path.getsize(out_path):,} bytes | dicts={n_dicts} clips={n_clips}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
