# cs2-server (Linux)

Headless CS2 dedicated server tool for Linux: the Linux counterpart of the Windows server launcher. One static x86-64 binary.

> [!WARNING]
> LAN / `-insecure` servers only. Never anything that touches official Valve or VAC servers. Players must use the game launcher at the same tick rate.

> [!IMPORTANT]
> **The Linux tick patch has no tables yet.** The Linux server libraries (`libengine2.so`, `libserver.so`) are different binaries from the Windows DLLs, so the Windows tables can't be used. Until a Linux build of CS2 has been analysed and its table added to [`../engine/sites_linux.h`](../engine/sites_linux.h), `start --tick 128/256` and `patch` refuse, print the SHA-256 of the server files, and change nothing. `--tick 64` runs normally. Everything else (install, plugins, modes, RCON, players, admins, matches) works independently of the patch.

## Needs

`curl`, `tar`, `unzip`, `find`, and for SteamCMD the 32-bit runtime (Debian/Ubuntu: `sudo apt install curl tar unzip lib32gcc-s1`).

## Quick start

```sh
cs2-server install                     # SteamCMD into ~/steamcmd, server into ~/cs2-server (~35 GB)
cs2-server plugins                     # Metamod, CounterStrikeSharp, MatchZy 0.9.3, Retakes 3.1.2, InstaDefuse 2.0.0
cs2-server start --tick 64 --mode competitive --map de_mirage --password secret
```

`start` runs in the foreground and the server's console is the terminal, so you type commands there. Use tmux or screen, or `cs2-server systemd` for a service unit. Ctrl+C or `cs2-server stop` (from another shell) stops it and puts the files back at 64 tick. The server is restarted after a crash, and gives up after 3 exits in 3 minutes.

## Commands

| | |
|---|---|
| `config show` / `config set <key> <value>` | keys: root, steamcmd, tick, mode, map, port, maxplayers, name, lan, noplugins, password, rcon, gslt |
| `install` | SteamCMD install / update (app 730), restores 64 tick first, copies `steamclient.so` to `~/.steam/sdk64` |
| `plugins`, `check` | install or update plugins / compare installed versions with the latest |
| `mode competitive\|wingman\|practice\|retakes` | MatchZy modes, or Retakes + InstaDefuse; never both active |
| `start [--tick --mode --map --port --maxplayers --name --password --rcon --lan\|--internet --gslt --noplugins]` | options are saved |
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

`../build_v4.sh linux` (static, needs gcc). `../build_v4.sh test` runs the self-test of the patch layer against a synthetic table. GitHub Actions builds it on every push (`.github/workflows/build.yml`).
