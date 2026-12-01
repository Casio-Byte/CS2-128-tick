# CS2 128-Tick Server Launcher 1.0

Windows launcher for a CS2 dedicated server at 64 / 128 / 256 tick. It handles SteamCMD install and updates, the tick patch, MatchZy (competitive / wingman / practice), Retakes + InstaDefuse, Deathmatch with expert bots or 1v1 Arenas, and has tabs for players, matches, admins, connection info and checks.

> [!WARNING]
> LAN / `-insecure` servers only. Players must use the Client Launcher at the **same** tick rate.

Release file: `CS2-128-Server-Launcher.zip` (`cs2_server_launcher.exe`, this README, `LICENSE`, `coverage_windows_1420.txt`).
Supported CS2 build: **1.42.0.1 (Nov 23 2026)**. Other builds are refused for 128/256; 64 tick still works.

## First run

1. **Folders.** Pick a server folder (default `C:\CS2Server`) and a SteamCMD folder (default `C:\CS2Server\steamcmd`). An existing `steamcmd.exe` there is used; otherwise SteamCMD is downloaded. Already have the server files? Pick the folder that contains `game` and skip step 2.
2. **Install / Update** installs or updates the CS2 dedicated server (app 730, anonymous login). A progress bar shows the phase, GB done / total, speed and time left. **Pause** suspends SteamCMD and **Cancel** stops it; running Install / Update again continues from what was already downloaded.
3. **Install plugins** downloads from the official release pages and adds Metamod to `game\csgo\gameinfo.gi`:
   - Metamod:Source 2.0 (latest dev build)
   - CounterStrikeSharp (latest, with runtime)
   - MatchZy 0.9.3
   - RetakesPlugin 3.1.2 (with map spawns)
   - cs2-instadefuse 2.0.0
   - CS2-Deathmatch (NockyCZ, latest release)
   - K4-Arenas 2.0.8 with its bots add-on (KitsuneLab)

   If one plugin fails to download, the others still install; a mode that needs the missing one warns at Start.
4. **Fix firewall** (asks for admin) removes Block rules for `cs2.exe` and allows UDP/TCP 27015.
5. Pick the **mode** and **tick rate**, then click **Start**. The server opens in its own CS2 window, where you can type console commands.

## Modes

| Mode | Plugins loaded |
|---|---|
| Competitive / Wingman | MatchZy |
| Practice | MatchZy in practice mode (`matchzy_autostart_mode 2`); players can also type `.prac` |
| Retakes + InstaDefuse | RetakesPlugin + InstaDefuse; the bomb is auto-planted by Retakes |
| Deathmatch + expert bots | CS2-Deathmatch on Valve's Deathmatch rules (`game_type 1`, `game_mode 2`). Bots on the hardest difficulty (`bot_difficulty 3`) fill every free slot (Slots); a player who joins takes a bot's place. **AK-47 + Desert Eagle only** (no buy menu), **infinite ammo**, no healthshots, no Zeus, no grenades. In chat: `!hs` headshot only |
| 1v1 Arenas (K4-Arenas) | K4-Arenas ladder: winners move up an arena, losers down. Its bots add-on puts an expert bot in an arena with no opponent. Every round is **AK-47 + Desert Eagle** (no warmup with random weapons, no 2v2/3v3 rounds), **infinite ammo**. In chat: `!challenge`. Needs an arena map, see below |

**Maps for 1v1 Arenas.** Arenas need an `am_` map with many small arenas, from the Steam Workshop. Type the map's Workshop ID (the number at the end of its Workshop link) in **Map**; a map given as a number is loaded with `+host_workshop_map`, which works for any mode. On a normal map K4-Arenas finds only one arena. Player preferences are kept until the map changes (K4-Arenas saves them only with a MySQL database, which the launcher doesn't set up).

**Weapons in Deathmatch and 1v1 Arenas.** On every Start in these modes the launcher writes the plugin's settings file (`addons\counterstrikesharp\configs\plugins\Deathmatch\Deathmatch.json` or `...\K4-Arenas\K4-Arenas.json`) with AK-47 + Desert Eagle only; the knife stays. A settings file that was there before is kept once as `*.before-launcher`.

**No healthshots in Deathmatch.** The CS2-Deathmatch plugin runs `game\csgo\cfg\deathmatch\deathmatch.cfg` on every map. Its own default file turns `sv_cheats` on for a moment, allows the Zeus and turns infinite ammo off, so the launcher writes its own on every Deathmatch Start: none dropped (`mp_death_drop_healthshot 0`), none carried (`ammo_item_limit_healthshot 0`), none given (`mp_items_prohibited 57`), no Zeus, no grenades. The plugin's file is kept once as `deathmatch.cfg.before-launcher`.

**Infinite ammo** (Deathmatch and 1v1 Arenas) comes from the launcher's CS2128Vote plugin: `sv_infinite_ammo 1` normally needs `sv_cheats 1`, which would unlock noclip and other cheats for everyone, so the plugin takes the cheat flag off that one setting instead. You still reload; the reserve never runs out. In every other mode it is switched off again.

Only the plugins the mode needs are loaded. Before every Start, the plugins the mode doesn't use are moved to `addons\counterstrikesharp\plugins\disabled`. Mode settings are written to `game\csgo\cfg\cs2launcher_<mode>.cfg` on every Start.

**Run without plugins** removes Metamod from `gameinfo.gi`, for when a CS2 update breaks CounterStrikeSharp. **Check updates** compares the CS2 build with the latest CounterStrikeSharp release, and the pinned plugin versions with their latest releases.

## Maps, `!rtv` and `!rtg`

**Maps tab.** Paste a Steam Workshop map link (or its number), pick the game mode it's for and click **Add**. The launcher looks the map's name up on Steam and adds it to that mode; the server downloads it from the Workshop the first time it loads. The maps installed on the server are listed too, for every mode they fit (the CS:GO pack's rules): `de_` / `cs_` maps for Competitive, Wingman, Practice and Deathmatch, plus Retakes if Retakes has spawns for the map; `am_` maps for 1v1 Arenas. **Ticked = in the vote.** Untick a map to leave it out; Workshop maps can be removed. Double-click (or **Open Workshop page**) opens a Workshop map in the browser. **Show** filters by mode.

The list is `game\csgo\cfg\cs2launcher\maps.txt`. The launcher's own plugin, **CS2128Vote** (in `plugin\CS2128Vote` next to the exe, copied into the server on every Start), reads it at every map change, so ticks take effect on the next map.

| In chat | |
|---|---|
| `!rtv` (or `rtv`, `rock the vote`) | when 60 % of the players have typed it (`cs2l_rtv_ratio`), everyone votes between up to 6 maps of the current mode in the vote, plus "Stay". The winner loads in the same mode. `!unrtv` takes your vote back |
| `!rtg` (or `rtg`, `rock the gamemode`) | same 60 %. Two votes: first the game mode (every other mode with a map in the vote, plus "Stay"), then the map, only maps of the winning mode. The launcher then **restarts the server in the new mode** (each mode loads different plugins), so players reconnect after about a minute (console: `retry`). `!unrtg` takes your vote back |

Both work in every mode, but never during a live Competitive / Wingman match (MatchZy's ready-up warmup is fine). Voting opens 30 s after a map loads; after a "Stay" result the next vote can start 3 minutes later. Votes are typed `!1`, `!2` … (20 s, `cs2l_vote_time`). `cs2l_rtv_enabled 0` turns both off.

## Skins: `!ws`

The launcher's second plugin, **CS2128Skins** (in `plugin\CS2128Skins` next to the exe), gives every player their own skins, knife, gloves, agents, stickers and name tags, saved per player. Same commands as the CS:GO Legacy Server Pack. It's on by default; untick **Skins plugin (!ws)** on the Server tab and the next Start removes it from the server (saved loadouts are kept).

| In chat | |
|---|---|
| `!ws` `!skins` `!loadout` | menu: weapon skins (by category → weapon → skin → wear), knife, gloves, agents, preset sets, stickers, reset |
| `!ws <name>` | skins for the weapon in your hand whose name contains the text, e.g. `!ws redline`, `!ws fade` |
| `!knife` `!gloves` `!agents` | straight to that menu. Agents are per team (T / CT) |
| `!presets` `!sets` | **preset sets**: a knife, gloves and a skin for every gun in one click, with colour-matched sticker crafts (below) |
| `!gen <weapon> <skin> [pattern] [wear] [sticker id] [sticker wear] …` | gen code, as in the CS:GO pack. Weapon: item number or name (`7`, `ak47`, `weapon_ak47`, `karambit`, `sport gloves`); skin: paint number; pattern 0–1000; wear 0–1; up to 5 stickers. `!gen` alone shows the code of the weapon in your hand |
| `!stickers` / `!sticker <slot 1-5> <name or id>` | stickers on the gun in your hand: `!sticker 1 crown foil` (a menu if several match), `!sticker 1 0` clears the slot |
| `!nametag <text>` | name tag on the weapon in your hand (`!nametag` alone removes it) |
| `!wsreset` | reset everything |

Changes show straight away: the weapon is swapped for a fresh copy with the same ammo. Gloves and agents change on the spot or from your next spawn. Picked-up weapons keep their owner's skin.

**Preset sets** (from the CS:GO pack; all factory new). The first sticker craft goes on rifles, SMGs, heavies and snipers, the second on pistols:

| Set | Knife | Gloves | Highlights |
|---|---|---|---|
| Ruby Inferno | Karambit Doppler (Ruby) | Driver Crimson Weave | AK Bloodsport, M4A4 Howl, AWP Wildfire |
| Sapphire Frost | Butterfly Doppler (Sapphire) | Sport Superconductor | AK Vulcan, M4A1-S Icarus Fell, USP Orion |
| Emerald Toxin | Bayonet Gamma Doppler (Emerald) | Hydra Emerald | AK Fire Serpent, AWP Containment Breach, Glock Emerald |
| Golden Lore | M9 Bayonet Lore | Sport Bronze Morph | AWP Dragon Lore, AK Gold Arabesque, Deagle Golden Koi |
| Candy Fade | Skeleton Fade | Specialist Fade | AWP Fade, Glock Fade, AK Neon Revolution |
| Printstream | Talon Doppler (Black Pearl) | Driver Snow Leopard | M4A1-S, USP-S and Deagle Printstream, Neo-Noir |
| Neon Dream | Stiletto Doppler (Phase 2) | Sport Vice | AWP Fever Dream, AK Neon Rider, M4A4 Cyber Security |
| Blue Gem | Karambit Case Hardened #387 | Hydra Case Hardened | AK Case Hardened #661, Five-SeveN CH #278 |
| Asiimov Orange | Huntsman Tiger Tooth | Hand Wraps CAUTION! | AK, M4A4 and AWP Asiimov, M4A1-S Chantico's Fire |

To change them, copy `plugin\CS2128Skins\data\presets.json` to `game\csgo\addons\counterstrikesharp\configs\plugins\CS2128Skins\presets.json` and edit that copy (the plugin folder is replaced on every Start).

**Saves:** one file per player, `game\csgo\addons\counterstrikesharp\configs\plugins\CS2128Skins\players\<SteamID64>.json`, written on every change and loaded when the player joins.

**Only for your own LAN / `-insecure` server.** Valve's server rules don't allow servers to show items players don't own; a GSLT (Internet servers) can be banned for it. Untick **Skins plugin (!ws)** before you open the server to the internet. A CS2 update can also move the game function the plugin uses; it then logs "the skin function was not found", menus and saves still work, and skins show again once `data\gamedata.json` is updated.

## Tick

Start patches the server's `engine2.dll`, `server.dll` and `client.dll` to the chosen rate. It also adds `-insecure` and `+sv_fps_max <rate>`, and puts `[128 tick]` in the server name so players can see the rate. Choosing 64 restores the original DLLs, and Install / Update restores 64 tick first.

Originals are backed up to `%LOCALAPPDATA%\CS2-128-tick\backup\`; nothing is stored in the server folder. Restore puts them back exactly (bytes, SHA-256, timestamps, attributes) and deletes the backup.

Patch coverage on 1.42.0.1 is 609 edits:
- **engine2:** 98 sites plus 1 instruction edit, which silences the `cl_tickpacket_recvmargin_window` spam.
- **server:** 197 sites.
- **client:** 301 sites.
- **Constants:** 4 per DLL.

The patch includes the dedicated-server frame cap, GOTV tick rate and delay, and lag compensation. Every use left alone is listed with its reason in `coverage_windows_1420.txt`.

## Tabs

The launcher talks to the server over RCON on localhost, with an automatic RCON password if you don't set one.

| Tab | What it does |
|---|---|
| **Server** | Settings (the map is a dropdown of the maps in `game\csgo\maps`, or a Workshop ID, **Skins plugin (!ws)** on/off); Install / plugins / firewall / Start / Stop; launcher log |
| **Maps** | The `!rtv` / `!rtg` map list: add Workshop maps for a game mode, tick which maps are in the vote (see [Maps, `!rtv` and `!rtg`](#maps-rtv-and-rtg)) |
| **Players** | Connected players, refreshed every 15 s via `status_json` (falls back to `status`). Kick, Ban, Bans list, open a Steam profile (or double-click), Make admin, Add to Team 1 / Team 2 for the Match tab. **Change map**: dropdown of installed maps (`changelevel`). Bans are kept in `%LOCALAPPDATA%\CS2-128-tick\bans.txt` (`steamid64\|name\|ip`; delete a line to unban), and banned players are kicked whenever they show up |
| **Match** | Builds a MatchZy match: team names, players as Steam profiles (one per line: profile link, SteamID64, `STEAM_0:x:y` or custom URL name), players per team, Bo1/Bo2/Bo3/Bo5, sides (knife / team 1 CT / team 2 CT). Maps: **Pick the maps in order** (Map 1–5) or **Veto from the ticked map pool**. **Resolve Steam profiles** turns each line into `SteamID64 Name`. **Load match on server** writes `game\csgo\cs2launcher_match.json` and runs `matchzy_loadmatch`. **End match** sends `css_endmatch`. Needs Competitive or Wingman mode with plugins on |
| **Connect** | Local IP(s), external IP, port, server / RCON password (Show to reveal), ready-to-copy `connect ip:port; password …` commands and `steam://connect` links for LAN and internet players, plus tick rate, mode and LAN/Internet setting. Also logged on every Start |
| **Info** | **Plugin check**: plugin files on disk (enabled / disabled, which ones the mode needs) and, while running, what actually loaded (`meta list`, `css_plugins list`), with LOADED / NOT LOADED per plugin and plugin errors from `console.log`. **Tick-rate check**: patched rate of the server DLLs, launch settings, and live replies from the server (`sv_fps_max`, the hostname's `[tick]` tag). In game, `cl_ticktiming print` shows **`FirstInput -> NetSend`**: about 14–15 ms at 64 tick, 6–7 ms at 128, about 3 ms at 256 |
| **Admins** | Add / edit / remove admins by Steam profile with CounterStrikeSharp flags (`@css/root` = everything, `@css/kick`, `@css/ban`, `@css/changemap` …) and optionally as MatchZy admin. Writes `game\csgo\addons\counterstrikesharp\configs\admins.json` and `game\csgo\cfg\MatchZy\admins.json`, and sends `css_reloadadmins` if the server is running (MatchZy reads its list on map change / restart). Groups / immunity entries in an existing `admins.json` are not kept |

## Steam server library

Before every Start (and after Install / Update), the launcher tests `game\bin\win64\steamclient64.dll` in a separate process. It loads the DLL and asks for `SteamClient023`, as CS2 does. If that fails, it logs why, updates SteamCMD and copies SteamCMD's matching `steamclient64.dll` + `tier0_s64.dll` + `vstdlib_s64.dll`, then falls back to the Steam client's copy.

The Steamworks SDK loads the `steamclient64.dll` registered by Steam (`HKCU\Software\Valve\Steam\ActiveProcess\SteamClientDll64`), even when Steam is closed. If that copy is too old, the launcher points the entry at the working server copy for the first 30 s of a start, then puts the original back. If the launcher was closed early, it does this on the next start. The real fix is updating Steam. Without a working library the server stops with `Failed to initialize Steamworks SDK for gameserver. No SteamClient023`.

## Logs and diagnostics

Every Start writes its own log to `%LOCALAPPDATA%\CS2-128-tick\logs\server_<date>_<time>.log` (button: **Open logs**). It contains:
- **Pre-start checks:** CS2 build, missing files, map file, Metamod line vs Metamod/CSS files, Visual C++ runtime, port in use, `cs2.exe` already running, write access, free space, patch state.
- **Console output:** the server's `console.log`, as `cs2>` lines.
- **On an unexpected exit:** the exit code and what it means, CS2's `console.log`, new crash dumps (`.mdmp`), and Windows Application error events for `cs2.exe`.

**Debug window:** tick it and Start. The server then runs in a console that stays open after CS2 exits, so its last message stays on screen. **Crash restart:** the server is restarted after a crash; the launcher gives up after 3 crashes in 3 minutes.

## Files

| | |
|---|---|
| Settings (incl. passwords / GSLT; never share or commit) | `%LOCALAPPDATA%\CS2-128-tick\server_launcher.ini` |
| Launcher log / per-start logs | `%LOCALAPPDATA%\CS2-128-tick\server_launcher.log`, `…\logs\` |
| Backups of the original DLLs | `%LOCALAPPDATA%\CS2-128-tick\backup\` |
| Bans | `%LOCALAPPDATA%\CS2-128-tick\bans.txt` |
| Map list for `!rtv` / `!rtg` | `game\csgo\cfg\cs2launcher\maps.txt` in the server folder (`state.txt` and `switch.txt` there are for the plugin) |
| Players' skins (`!ws`) | `game\csgo\addons\counterstrikesharp\configs\plugins\CS2128Skins\players\` in the server folder |

Plugins are downloaded on your PC from their official release pages; nothing from them is stored in this repository.

## Build

From the repository root: `./build.sh windows` (MinGW-w64 cross compiler) or `build.bat` (MSYS2). `cs2server.ps1` (SteamCMD, plugins, modes) is embedded in the exe as a resource (`server.rc`) and extracted at start. Output: `dist/windows/cs2_server_launcher.exe`.
