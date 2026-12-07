#!/usr/bin/env python3
"""
ShadesData Pack Compiler (v2.1)
Compiles raw ragetools/vi-data JSON datasets (GTA VI xboxsx-930) into ultra-fast,
zero-dependency UTF-8 TSV .spack files under ScriptHookVI_v1.0_Public_Release/scripts/ShadesData/.
"""

import json
import os
import re
import sys

DEFAULT_SRC = os.environ.get("VI_DATA_DIR", "")
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.normpath(os.path.join(SCRIPT_DIR, "..", "..", "ScriptHookVI_v1.0_Public_Release", "scripts", "ShadesData"))


def joaat(s: str) -> int:
    h = 0
    for b in s.lower().encode("utf-8"):
        h = (h + b) & 0xFFFFFFFF
        h = (h + ((h << 10) & 0xFFFFFFFF)) & 0xFFFFFFFF
        h ^= (h >> 6)
    h = (h + ((h << 3) & 0xFFFFFFFF)) & 0xFFFFFFFF
    h ^= (h >> 11)
    h = (h + ((h << 15) & 0xFFFFFFFF)) & 0xFFFFFFFF
    return h


def parse_hex(val, fallback_str: str = "") -> int:
    if isinstance(val, int):
        return val & 0xFFFFFFFF
    if isinstance(val, str):
        v = val.strip()
        if v.startswith("0x") or v.startswith("0X"):
            try:
                return int(v, 16) & 0xFFFFFFFF
            except ValueError:
                pass
    if fallback_str:
        return joaat(fallback_str)
    return 0


def clean(s) -> str:
    if s is None:
        return ""
    return str(s).replace("\t", " ").replace("\r", " ").replace("\n", " ").strip()


def load_json(src_dir: str, name: str):
    with open(os.path.join(src_dir, name), "r", encoding="utf-8") as f:
        return json.load(f)


def build_world_pack(src_dir: str, out_dir: str):
    lines = ["#SHADES_SPACK_V1\tWORLD"]

    # 1. INTERIORS (positioned MLOs)
    interiors = load_json(src_dir, "interiors.json").get("interiors", [])
    lines.append("[INTERIORS]")
    int_count = 0
    for it in interiors:
        pos = it.get("pos")
        if not pos or len(pos) < 3:
            continue
        name = clean(it.get("name"))
        disp = clean(it.get("displayName")) or name
        grp = clean(it.get("group") or "unique")
        h = parse_hex(it.get("hash"), name)
        rooms = int(it.get("roomCount") or 0)
        ents = int(it.get("entities") or 0)
        lines.append(f"{h:08X}\t{grp}\t{disp}\t{name}\t{float(pos[0]):.2f}\t{float(pos[1]):.2f}\t{float(pos[2]):.2f}\t{rooms}\t{ents}")
        int_count += 1

    # 2. LOCATIONS (positioned world locations)
    locs = load_json(src_dir, "locations.json").get("locations", [])
    lines.append("[LOCATIONS]")
    loc_count = 0
    for lc in locs:
        c = lc.get("center")
        if not isinstance(c, dict) or "x" not in c or "y" not in c:
            continue
        name = clean(lc.get("name"))
        disp = clean(lc.get("displayName")) or name
        kind = clean(lc.get("kind") or "location")
        reg = clean(lc.get("region") or lc.get("county") or "Leonida")
        h = parse_hex(lc.get("hash"), name)
        x = float(c.get("x", 0.0))
        y = float(c.get("y", 0.0))
        z = float(c.get("z", 0.0)) if c.get("z") is not None else -999.0
        lines.append(f"{h:08X}\t{kind}\t{reg}\t{disp}\t{x:.2f}\t{y:.2f}\t{z:.2f}")
        loc_count += 1

    # 3. WEATHERS (all 168)
    weathers = load_json(src_dir, "weather.json").get("weathers", [])
    lines.append("[WEATHERS]")
    w_count = 0
    for w in weathers:
        name = clean(w.get("name"))
        if not name:
            continue
        cat = clean(w.get("category") or "base")
        h = parse_hex(w.get("hash"), name)
        rain = float(w.get("rain") or 0.0)
        fog = float(w.get("fog") or 0.0)
        wave = float(w.get("ocean_wave_amplitude") or 0.0)
        lines.append(f"{h:08X}\t{cat}\t{name}\t{rain:.2f}\t{fog:.2f}\t{wave:.2f}")
        w_count += 1

    # 4. TIMECYCLES (all 4,564)
    tcs = load_json(src_dir, "timecycles.json").get("modifiers", [])
    lines.append("[TIMECYCLES]")
    tc_count = 0
    for t in tcs:
        name = clean(t.get("name"))
        if not name:
            continue
        grp = clean(t.get("group") or "misc")
        h = parse_hex(t.get("hash"), name)
        params = int(t.get("params") or 0)
        lines.append(f"{h:08X}\t{grp}\t{name}\t{params}")
        tc_count += 1

    # 5. EXPLOSIONS (all 68)
    exps = load_json(src_dir, "explosions.json").get("explosions", [])
    lines.append("[EXPLOSIONS]")
    exp_count = 0
    for e in exps:
        idx = int(e.get("index", exp_count))
        tag = clean(e.get("tag") or f"EXP_{idx}")
        h = parse_hex(e.get("hash"), tag)
        rad = float(e["end_radius"]) if e.get("end_radius") is not None else 5.0
        dmg = float(e["damage_at_centre"]) if e.get("damage_at_centre") is not None else 100.0
        frc = float(e["force_factor"]) if e.get("force_factor") is not None else 10.0
        lines.append(f"{idx}\t{h:08X}\t{tag}\t{rad:.2f}\t{dmg:.1f}\t{frc:.1f}")
        exp_count += 1

    # 6. RADIO STATIONS (all 143)
    radios = load_json(src_dir, "radio.json").get("stations", [])
    lines.append("[RADIO]")
    rad_count = 0
    for r in radios:
        name = clean(r.get("name"))
        if not name:
            continue
        disp = clean(r.get("displayName")) or name
        h = parse_hex(r.get("hash"), name)
        wheel = 1 if r.get("onWheel") else 0
        hidden = 1 if r.get("hidden") else 0
        tracks = int(r.get("trackCount") or 0)
        lines.append(f"{h:08X}\t{wheel}\t{hidden}\t{tracks}\t{disp}\t{name}")
        rad_count += 1

    # 7. PTFX ASSETS & EFFECTS (226 assets, ~3,487 effects)
    ptfx_assets = load_json(src_dir, "ptfx.json").get("assets", [])
    lines.append("[PTFX]")
    ptfx_count = 0
    for a in ptfx_assets:
        aname = clean(a.get("name"))
        if not aname:
            continue
        for eff in a.get("effects", []):
            ename = clean(eff.get("name"))
            if not ename:
                continue
            loops = int(eff.get("num_loops") or 0)
            lines.append(f"{aname}\t{ename}\t{loops}")
            ptfx_count += 1

    # 8. SCENARIOS (resolved named scenarios)
    scenarios = load_json(src_dir, "scenarios.json").get("scenarios", [])
    lines.append("[SCENARIOS]")
    scen_count = 0
    for sc in scenarios:
        if not sc.get("name_resolved"):
            continue
        name = clean(sc.get("name"))
        grp = clean(sc.get("group") or "general")
        prop = clean(sc.get("prop") or "")
        h = parse_hex(sc.get("hash"), name)
        lines.append(f"{h:08X}\t{grp}\t{name}\t{prop}")
        scen_count += 1

    # 9. CRIMES (resolved named crimes)
    crimes = load_json(src_dir, "crimes.json").get("crimes", [])
    lines.append("[CRIMES]")
    crime_count = 0
    for cr in crimes:
        name = clean(cr.get("name") or cr.get("tag") or "")
        if not name:
            continue
        h = parse_hex(cr.get("hash"), name)
        lines.append(f"{h:08X}\t{name}")
        crime_count += 1

    out_path = os.path.join(out_dir, "world.spack")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[world.spack] {os.path.getsize(out_path):,} bytes | interiors={int_count} locs={loc_count} weathers={w_count} tc={tc_count} exp={exp_count} radio={rad_count} ptfx={ptfx_count} scen={scen_count} crimes={crime_count}")


def build_armory_pack(src_dir: str, out_dir: str):
    items_raw = load_json(src_dir, "items.json").get("items", [])
    weapons_raw = load_json(src_dir, "weapons.json").get("weapons", [])

    # Build hash -> displayName + price lookup from items.json
    item_info = {}
    for it in items_raw:
        h = parse_hex(it.get("id"))
        if h:
            disp = clean(it.get("displayName") or it.get("name") or "")
            cat = clean(it.get("category") or "")
            price = int(it.get("price") or 0)
            item_info[h] = (disp, cat, price)

    lines = ["#SHADES_SPACK_V1\tARMORY"]
    lines.append("[WEAPON_ATTACH]")

    hex_re = re.compile(r"0x[0-9A-Fa-f]{6,8}")
    att_count = 0
    wpn_with_att = 0

    for w in weapons_raw:
        wname = clean(w.get("name"))
        whash = parse_hex(w.get("hash"), wname)
        slots = w.get("slots") or {}
        if not slots or not whash:
            continue
        seen_for_wep = set()
        added_any = False
        for slot_name, entries in slots.items():
            if not isinstance(entries, list):
                continue
            sn = clean(slot_name)
            if sn.lower() in ("root", "follower", "ammo", "accessory_mount", "riser"):
                continue
            for ent in entries:
                cond = ent.get("condition")
                if not cond:
                    continue
                model = clean(ent.get("model") or "")
                lbl = clean(ent.get("label") or "")
                for m in hex_re.findall(str(cond)):
                    chash = int(m, 16) & 0xFFFFFFFF
                    if chash == 0 or chash in seen_for_wep:
                        continue
                    seen_for_wep.add(chash)
                    # Resolve best human label: weapons.json label -> items.json displayName -> model name
                    disp = lbl
                    if not disp and chash in item_info and item_info[chash][0]:
                        disp = item_info[chash][0]
                    if not disp:
                        disp = model or f"Comp_{chash:08X}"
                    lines.append(f"{whash:08X}\t{chash:08X}\t{sn}\t{disp}\t{model}")
                    att_count += 1
                    added_any = True
        if added_any:
            wpn_with_att += 1

    # Also emit catalog_sp items for key grantable categories (consumable, tool, ammo, weapon_mod, weapon_decoration, container, bundle, collectible)
    lines.append("[CATALOG_ITEMS]")
    keep_cats = {"consumable", "tool", "ammo", "container", "bundle", "valuable", "document", "collectible", "weapon_mod", "weapon_decoration", "vehicle_mod"}
    cat_count = 0
    for it in items_raw:
        cat = clean(it.get("category") or "")
        if cat not in keep_cats:
            continue
        h = parse_hex(it.get("id"))
        if not h:
            continue
        disp = clean(it.get("displayName") or it.get("name") or f"Item_{h:08X}")
        price = int(it.get("price") or 0)
        lines.append(f"{h:08X}\t{cat}\t{disp}\t{price}")
        cat_count += 1

    out_path = os.path.join(out_dir, "armory.spack")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[armory.spack] {os.path.getsize(out_path):,} bytes | weapons_with_att={wpn_with_att} attachments={att_count} catalog_items={cat_count}")


def build_objects_pack(src_dir: str, out_dir: str):
    objs = load_json(src_dir, "objects.json").get("objects", [])
    lines = ["#SHADES_SPACK_V1\tOBJECTS", "[OBJECTS]"]
    count = 0
    for o in objs:
        name = clean(o.get("name"))
        if not name:
            continue
        grp = clean(o.get("group") or "misc")
        h = joaat(name)
        arch = o.get("archetype") or {}
        bmin = arch.get("bb_min") or [-0.5, -0.5, 0.0]
        bmax = arch.get("bb_max") or [0.5, 0.5, 1.0]
        lod = float(arch["lod_dist"]) if arch.get("lod_dist") is not None else 60.0
        if len(bmin) < 3: bmin = [-0.5, -0.5, 0.0]
        if len(bmax) < 3: bmax = [0.5, 0.5, 1.0]
        lines.append(
            f"{h:08X}\t{grp}\t{name}\t{float(bmin[0]):.3f}\t{float(bmin[1]):.3f}\t{float(bmin[2]):.3f}\t"
            f"{float(bmax[0]):.3f}\t{float(bmax[1]):.3f}\t{float(bmax[2]):.3f}\t{lod:.1f}"
        )
        count += 1

    out_path = os.path.join(out_dir, "objects.spack")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[objects.spack] {os.path.getsize(out_path):,} bytes | objects={count}")


def build_actors_pack(src_dir: str, out_dir: str):
    peds = load_json(src_dir, "peds.json").get("kits", [])
    anims = load_json(src_dir, "animations.json").get("dictionaries", [])

    lines = ["#SHADES_SPACK_V1\tACTORS", "[PEDS]"]
    ped_count = 0
    for p in peds:
        name = clean(p.get("name"))
        if not name:
            continue
        h = joaat(name)
        tags = p.get("tags") or {}
        # Flatten notable tag tokens (gender/animal/age/rarity)
        flat = []
        for tk, tv in tags.items():
            if isinstance(tv, list):
                for v in tv:
                    sv = clean(v)
                    if sv and not sv.startswith("hash_"):
                        flat.append(sv)
        tag_str = ",".join(sorted(set(flat))[:8])
        lines.append(f"{h:08X}\t{name}\t{tag_str}")
        ped_count += 1

    lines.append("[ANIM_DICTS]")
    anim_count = 0
    for a in anims:
        name = clean(a.get("name"))
        if not name:
            continue
        folder = clean(a.get("folder") or "")
        clips = int(a.get("clips") or 0)
        h = joaat(name)
        lines.append(f"{h:08X}\t{folder}\t{name}\t{clips}")
        anim_count += 1

    out_path = os.path.join(out_dir, "actors.spack")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[actors.spack] {os.path.getsize(out_path):,} bytes | peds={ped_count} anim_dicts={anim_count}")


def main():
    src_dir = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_SRC
    out_dir = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_OUT
    if not src_dir or not os.path.isdir(src_dir):
        print("Usage: python build_shades_data.py <vi-data-dir> [out-dir] (or set VI_DATA_DIR env var)", file=sys.stderr)
        sys.exit(1)
    os.makedirs(out_dir, exist_ok=True)
    print(f"Building ShadesData packs from {src_dir} -> {out_dir}")
    build_world_pack(src_dir, out_dir)
    build_armory_pack(src_dir, out_dir)
    build_objects_pack(src_dir, out_dir)
    build_actors_pack(src_dir, out_dir)
    total = sum(os.path.getsize(os.path.join(out_dir, f)) for f in os.listdir(out_dir) if f.endswith(".spack"))
    print(f"Done! Total ShadesData size: {total / (1024*1024):.2f} MB")


if __name__ == "__main__":
    main()
