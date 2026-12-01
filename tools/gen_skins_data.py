#!/usr/bin/env python3
"""Builds server-plugin/CS2128Skins/data/items.json and presets.json.

items.json comes from ByMykel's CSGO-API (MIT, https://github.com/ByMykel/CSGO-API):
    python3 tools/gen_skins_data.py <dir with skins.json agents.json stickers.json> [csgo_loadout_presets.cfg]
Download the three files from https://raw.githubusercontent.com/ByMykel/CSGO-API/main/public/api/en/<name>.json

presets.json is converted from the CS:GO Legacy Server Pack's csgo_loadout_presets.cfg (same ids in CS2).
Every id in a preset is checked against items.json; anything CS2 does not have is dropped and listed.
"""
import json, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
out_dir = os.path.join(here, "..", "server-plugin", "CS2128Skins", "data")
src = sys.argv[1]
load = lambda n: json.load(open(os.path.join(src, n), encoding="utf-8"))

skins_in, agents_in, stickers_in = load("skins.json"), load("agents.json"), load("stickers.json")

weapons, skins = {}, []
for s in skins_in:
    w, cat = s["weapon"], (s.get("category") or {}).get("name", "")
    d = int(w["weapon_id"])
    cls = w["id"] if w["id"].startswith("weapon_") or cat == "Gloves" else "weapon_" + w["id"]
    weapons.setdefault(d, {"def": d, "cls": cls, "name": w["name"], "cat": cat})
    if s.get("paint_index") in (None, "", "0"):
        continue
    name = s["pattern"]["name"] if s.get("pattern") else s["name"].split(" | ", 1)[-1]
    if s.get("phase"):
        name += " (" + s["phase"] + ")"
    skins.append({"def": d, "paint": int(s["paint_index"]), "name": name,
                  "min": round(float(s.get("min_float") or 0), 4), "max": round(float(s.get("max_float") or 1), 4),
                  "legacy": bool(s.get("legacy_model"))})

agents = []
for a in agents_in:
    team = {"terrorists": "T", "counter-terrorists": "CT"}.get((a.get("team") or {}).get("id"))
    if team and a.get("model_player"):
        agents.append({"name": a["name"], "team": team, "model": a["model_player"]})

stickers = [[int(s["id"].split("-")[1]), s["name"].replace("Sticker | ", "", 1)]
            for s in stickers_in if re.fullmatch(r"sticker-\d+", s["id"])]

order = {"Pistols": 0, "Rifles": 1, "SMGs": 2, "Heavy": 3, "Equipment": 4, "Knives": 5, "Gloves": 6}
wl = sorted(weapons.values(), key=lambda w: (order.get(w["cat"], 9), w["name"]))
skins.sort(key=lambda s: (s["def"], s["name"].lower()))
agents.sort(key=lambda a: (a["team"], a["name"]))
os.makedirs(out_dir, exist_ok=True)
items = {"source": "ByMykel/CSGO-API (MIT) - regenerate with tools/gen_skins_data.py",
         "weapons": wl, "skins": skins, "agents": agents, "stickers": stickers}
with open(os.path.join(out_dir, "items.json"), "w", encoding="utf-8", newline="\n") as f:
    json.dump(items, f, ensure_ascii=False, separators=(",", ":"))
print(f"items.json: {len(wl)} weapons, {len(skins)} skins, {len(agents)} agents, {len(stickers)} stickers")

if len(sys.argv) < 3:
    sys.exit(0)

# --- presets: Valve KeyValues -> JSON
def kv(text):
    text = re.sub(r"//[^\n]*", "", text)
    toks = re.findall(r'"([^"]*)"|([{}])', text)
    toks = [a if b == "" else b for a, b in toks]
    def block(i):
        d = {}
        while i < len(toks) and toks[i] != "}":
            k = toks[i]
            if toks[i + 1] == "{":
                v, i = block(i + 2)
                d[k] = v; i += 1
            else:
                d[k] = toks[i + 1]; i += 2
        return d, i
    k = toks[0]
    return {k: block(2)[0]}

pres = kv(open(sys.argv[2], encoding="utf-8").read())["Presets"]
paints = {(s["def"], s["paint"]) for s in skins}
sticker_ids = {s[0] for s in stickers}
out, dropped = [], []
for name, p in pres.items():
    knife, glove = int(p.get("knife", 0)), int(p.get("glove", 0))
    e = {"name": name, "description": p.get("description", ""),
         "knife": knife, "knife_paint": int(p.get("knife_paint", 0)), "knife_seed": int(p.get("knife_seed", 0)),
         "glove": glove, "glove_paint": int(p.get("glove_paint", 0)), "glove_seed": int(p.get("glove_seed", 0)),
         "weapons": []}
    if knife not in weapons or (e["knife_paint"] and (knife, e["knife_paint"]) not in paints):
        dropped.append(f"{name}: knife {knife}/{e['knife_paint']}"); e["knife"] = e["knife_paint"] = 0
    if glove not in weapons or (glove, e["glove_paint"]) not in paints:
        dropped.append(f"{name}: gloves {glove}/{e['glove_paint']}"); e["glove"] = e["glove_paint"] = 0
    for d, w in p.get("weapons", {}).items():
        d, paint = int(d), int(w.get("paint", 0))
        if (d, paint) not in paints:
            dropped.append(f"{name}: weapon {d} paint {paint}"); continue
        st = [int(x) for x in w.get("stickers", "").split()]
        bad = [x for x in st if x and x not in sticker_ids]
        if bad: dropped.append(f"{name}: weapon {d} stickers {bad}")
        st = [x if x in sticker_ids else 0 for x in st]
        e["weapons"].append({"def": d, "paint": paint, "seed": int(w.get("seed", 0)), "stickers": st})
    out.append(e)
with open(os.path.join(out_dir, "presets.json"), "w", encoding="utf-8", newline="\n") as f:
    json.dump({"presets": out}, f, ensure_ascii=False, indent=1)
print(f"presets.json: {len(out)} presets, {sum(len(e['weapons']) for e in out)} weapon skins")
for d in dropped: print("  dropped (not in CS2):", d)
