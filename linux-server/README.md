# CS2 128-Tick Linux Server (`cs2-server`) 1.0

Command-line tool for a CS2 dedicated server on Linux: the Linux counterpart of the Windows Server Launcher, as one static x86-64 binary. It handles SteamCMD install and updates, the 64 / 128 / 256 tick patch, MatchZy / Retakes + InstaDefuse / Deathmatch / 1v1 Arenas modes, RCON, players, admins and matches.

> [!WARNING]
> LAN / `-insecure` servers only. Never anything that touches official Valve or VAC servers. Players must use the Client Launcher at the **same** tick rate.

Release file: `CS2-128-Server-Linux-x86_64.tar.gz` (`cs2-server`, this README, `LICENSE`, `coverage_linux_1420.txt`).

## Tick patch on Linux

Supported build: **CS2 1.42.0.1 (Nov 23 2026)**, the same build as the Windows tables. The Linux libraries are clang builds and differ from the Windows DLLs, so they have their own tables ([`../engine/sites_linux.h`](../engine/sites_linux.h)). They were made with the same method ([`../tools/linux`](../tools/linux/README.md)) and cross-checked against the reviewed Windows decisions:

| | patched | left alone |
|---|---|---|
| `libengine2.so` | 141 sites + 1 instruction edit (the `cl_tickpacket_recvmargin_window` warning) | 36 |
| `libserver.so` | 291 | 84 |
| `libclient.so` | 615 | 152 |

Each library also gets 4 new constants (rate and 1/rate, float and double) written into int3 padding. `libengine2.so` additionally gets 2 vector constants, because clang turns some tick maths into vector instructions. Every site left alone is listed with its reason in [`../docs/coverage_linux_1420.txt`](../docs/coverage_linux_1420.txt).

Any other build is refused with nothing changed, and `--tick 64` always works. **Tested:** patching, verification and exact restore against copies of the real 1.42.0.1 libraries. **Not tested:** a real Linux CS2 server running at 128/256 tick.

## Needs

`curl`, `tar`, `unzip`, `find`, and for SteamCMD the 32-bit runtime (Debian/Ubuntu: `sudo apt install curl tar unzip lib32gcc-s1`).

## Quick start

```sh
./cs2-server install                   # SteamCMD into ~/steamcmd, server into ~/cs2-server (~35 GB)
./cs2-server plugins                   # Metamod, CounterStrikeSharp, MatchZy 0.9.3, Retakes 3.1.2, InstaDefuse 2.0.0,
                                       # CS2-Deathmatch (latest), K4-Arenas 2.0.8 + bots add-on
./cs2-server start --tick 128 --mode competitive --map de_mirage --password secret
```

`start` runs in the foreground and the server's console is the terminal, so you type commands there. Use tmux or screen, or `cs2-server systemd` for a service unit. Ctrl+C or `cs2-server stop` (from another shell) stops it and puts the files back at 64 tick. The server is restarted after a crash, and gives up after 3 exits in 3 minutes.

## Commands

| | |
|---|---|
| `config show` / `config set <key> <value>` | keys: root, steamcmd, tick, mode, map, port, maxplayers, name, lan, noplugins, skins, password, rcon, gslt |
| `install` | SteamCMD install / update (app 730), restores 64 tick first, copies `steamclient.so` to `~/.steam/sdk64` |
| `plugins`, `check` | install or update plugins / compare installed versions with the latest |
| `mode competitive\|wingman\|practice\|retakes\|deathmatch\|arenas` | only the plugins of the mode are loaded. `deathmatch`: CS2-Deathmatch with expert bots filling the free slots. `arenas`: K4-Arenas 1v1 ladder with bots. Both: AK-47 + Desert Eagle only, infinite ammo; deathmatch also has no healthshots, no Zeus and no grenades (`cfg/deathmatch/deathmatch.cfg` is written on every deathmatch start) (from the CS2128Vote plugin, without `sv_cheats`) (the plugin's settings file is written on every start; an earlier one is kept once as `*.before-launcher`). `arenas` needs an `am_` Workshop map: `--map <Workshop ID>` (a numeric map is loaded with `+host_workshop_map`) |
| `start [--tick --mode --map --port --maxplayers --name --password --rcon --lan\|--internet --gslt --noplugins --skins\|--noskins]` | options are saved |
| `maps [list [mode]]`, `maps add <link\|id> <mode>`, `maps remove <id>`, `maps vote <map\|id> on\|off [mode]`, `maps server` | the `!rtv` / `!rtg` map list (`[x]` = in the vote): Steam Workshop maps per game mode plus the server's own maps for every mode they fit. Stored in `game/csgo/cfg/cs2launcher/maps.txt`; the CS2128Vote plugin (in `plugin/CS2128Vote` next to `cs2-server`, copied in on every start) reads it at every map change. In chat: `!rtv` (map vote in the current mode) and `!rtg` (game mode vote, then map vote; the server restarts in the new mode), 60 % of the players, not during a live competitive / wingman match. See the [Windows README](../server-launcher/README.md#maps-rtv-and-rtg) for the rules |
| `!ws` skins (in chat) | the CS2128Skins plugin (in `plugin/CS2128Skins` next to `cs2-server`, copied in on every start): skins, knives, gloves, agents, stickers, name tags, 9 preset sets (`!presets`) and `!gen`, saved per player in `game/csgo/addons/counterstrikesharp/configs/plugins/CS2128Skins/players/`. On by default; `--noskins` (or `config set skins 0`) removes it on the next start. LAN / `-insecure` only: a GSLT can be banned for skin plugins. Commands: [Windows README](../server-launcher/README.md#skins-ws) |
| `stop`, `status`, `systemd` | |
| `tick`, `patch <128\|256>`, `restore` | tick state, patch, exact restore |
| `rcon <command>`, `players`, `kick <userid>` | over RCON on 127.0.0.1 (automatic password if none is set) |
| `ban <profile>`, `unban <profile>`, `bans` | banned players are kicked when seen while `start` runs |
| `map <name>`, `maps` | changelevel / installed maps |
| `match <file.json>`, `endmatch` | MatchZy match file (`matchzy_loadmatch`) / `css_endmatch` |
| `admins [list]`, `admins add <profile> [flags] [--matchzy]`, `admins remove <profile>` | CounterStrikeSharp `admins.json` (+ MatchZy admins) |
| `connect` | local / external IP, port, password, connect lines |

A profile is a profile link, SteamID64, `STEAM_0:x:y`, `[U:1:n]` or a custom URL name.

## Files

| | |
|---|---|
| settings (contains passwords / GSLT, mode 600) | `~/.config/cs2-128-tick/server.conf` |
| backups of the original server libraries | `~/.local/share/cs2-128-tick/backup/<hash of the server path>/` (outside the game folder) |
| logs, one per start | `~/.local/state/cs2-128-tick/logs/` |
| bans | `~/.local/share/cs2-128-tick/bans.txt` |

XDG variables are respected. Restore writes the original bytes back, puts the mode (and owner, when run as root) and access/modify times back, verifies the SHA-256 and deletes the backup. Linux has no settable change time. Files are replaced by write-then-rename, so a running server never sees a half-written library.

## Build

`../build.sh linux` (static, needs gcc). `../build.sh test` runs the self-test of the patch layer against a synthetic table. GitHub Actions builds it on every push (`.github/workflows/build.yml`).
