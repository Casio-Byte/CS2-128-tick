# CS2128Vote

The Server Launchers' own [CounterStrikeSharp](https://github.com/roflmuffin/CounterStrikeSharp) plugin: `!rtv` (rock the vote) and `!rtg` (rock the gamemode), with the rules of the CS:GO Legacy Server Pack. It also gives **infinite ammo in deathmatch and arenas** (`sv_infinite_ammo 1` without `sv_cheats`: the cheat flag is taken off that one ConVar; other modes get it back, switched off).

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

Build: `./build.sh plugin` (needs the .NET 10 SDK) → `dist/plugin/CS2128Vote/CS2128Vote.dll`. GitHub Actions builds it for the release files.
