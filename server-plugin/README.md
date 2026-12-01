# Server plugins

The Server Launchers' own [CounterStrikeSharp](https://github.com/roflmuffin/CounterStrikeSharp) plugins, MIT like the rest of the repo. Both launchers copy them from `plugin/` next to the program into `game/csgo/addons/counterstrikesharp/plugins/` on every Start.

Build: `./build.sh plugin` (needs the .NET 10 SDK) → `dist/plugin/<name>/`. GitHub Actions builds them for the release files.

## CS2128Vote

`!rtv` (rock the vote) and `!rtg` (rock the gamemode), with the rules of the CS:GO Legacy Server Pack. It also gives **infinite ammo in deathmatch and arenas** (`sv_infinite_ammo 1` without `sv_cheats`: the cheat flag is taken off that one ConVar; other modes get it back, switched off).

The launchers copy it into `game/csgo/addons/counterstrikesharp/plugins/CS2128Vote/` on every Start, in every mode. It reads `game/csgo/cfg/cs2launcher/`:

| File | Written by | Holds |
|---|---|---|
| `maps.txt` | launcher (Maps tab / `cs2-server maps`) | `mode<TAB>map<TAB>workshop id (0 = on the server)<TAB>in vote (1/0)<TAB>title` |
| `state.txt` | launcher, at every Start | `mode=<mode>`, `launcher=1` |
| `switch.txt` | plugin, when `!rtg` picks another mode | `mode<TAB>map<TAB>workshop id`; the plugin then quits the server and the launcher restarts it in that mode |
| `workshop_names.txt` | plugin | Workshop ID → map name, learned when a Workshop map loads |

| ConVar | Default | |
|---|---|---|
| `cs2l_rtv_enabled` | `1` | `!rtv` and `!rtg` allowed |
| `cs2l_rtv_ratio` | `0.6` | share of the players needed to start a vote |
| `cs2l_vote_time` | `20` | seconds a vote stays open |

## CS2128Skins

`!ws` skins, knives, gloves, agents, stickers, name tags, preset sets and `!gen`, saved per player. Commands and preset list: [Server Launcher README](../server-launcher/README.md#skins-ws). Copied only while the launcher's skins setting is on (Windows: **Skins plugin (!ws)**; Linux: `skins=1`, `--skins` / `--noskins`); switched off, the next Start removes the plugin folder.

| File | |
|---|---|
| `data/items.json` | weapons, skins (paint number, float range, legacy model), agents, stickers. Generated from [ByMykel/CSGO-API](https://github.com/ByMykel/CSGO-API) (MIT) by `tools/gen_skins_data.py` |
| `data/presets.json` | the 9 preset sets, converted from the CS:GO pack's `csgo_loadout_presets.cfg` by the same script (every id checked against `items.json`). `configs/plugins/CS2128Skins/presets.json` overrides it |
| `data/gamedata.json` | the byte signature of `CAttributeList::SetOrAddAttributeValueByName`, as published by [cs2-WeaponPaints](https://github.com/Nereziel/cs2-WeaponPaints) (Nereziel). Checked: matches exactly once in the 1.42.0.1 Linux `libserver.so`. No WeaponPaints code is used |
| `configs/plugins/CS2128Skins/players/<SteamID64>.json` | one saved loadout per player |

How it works: when a weapon entity spawns for a player with a loadout, the plugin sets the fallback paint kit / seed / wear, a new item ID and the `set item texture prefab / seed / wear` attributes (and `sticker slot N id / wear`); knives also get the new item definition (`ChangeSubclass`). Gloves are written to the pawn's `m_EconGloves` on spawn; agents use `SetModel`. To show a change at once, the weapon is replaced with a fresh copy (same clip and reserve ammo).

Update the data after a CS2 case or sticker drop:

```
mkdir -p /tmp/csapi && for n in skins agents stickers; do
  curl -fsSL -o /tmp/csapi/$n.json https://raw.githubusercontent.com/ByMykel/CSGO-API/main/public/api/en/$n.json; done
python3 tools/gen_skins_data.py /tmp/csapi path/to/csgo_loadout_presets.cfg
```

For your own LAN / `-insecure` servers only: Valve's server rules don't allow showing items players don't own, and a GSLT can be banned for it.
