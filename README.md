# CS2 128-Tick

Run Counter-Strike 2 at **128 tick** (or 256, experimental) on your own LAN / `-insecure` server.
CS2's tick rate is compiled into the game, so this project patches it, and puts the original files back exactly when you're done.

Three programs, all version **1.0**:

| Program | For | Release file |
|---|---|---|
| [**Client Launcher**](game-launcher/README.md) | Players on Windows: patches the game, launches CS2 with `-insecure`, restores 64 tick when CS2 closes | `CS2-128-Client-Launcher.zip` |
| [**Server Launcher**](server-launcher/README.md) | A Windows dedicated server: SteamCMD install/update, tick patch, MatchZy / Retakes / Deathmatch / 1v1 Arenas modes, Workshop maps with `!rtv` / `!rtg`, `!ws` skins, players, matches, admins | `CS2-128-Server-Launcher.zip` |
| [**Linux Server**](linux-server/README.md) (`cs2-server`) | A Linux dedicated server: the same features as a command-line tool, with a systemd unit | `CS2-128-Server-Linux-x86_64.tar.gz` |

> [!WARNING]
> **Never connect to official Valve servers while patched.** That includes matchmaking, Premier and VAC-secured community servers. Modified game files can get your Steam account **VAC banned**, and Valve does not reverse VAC bans.
> Only use this on your own server, with the game and the server started with `-insecure`. The launchers do this for you and restore the original files afterwards.
>
> This project is not affiliated with or endorsed by Valve.

**Supported CS2 build: 1.42.0.1 (Nov 23 2026).** Every file is checked by SHA-256 before anything is written. Any other build is refused and nothing is changed; 64 tick always works. After a CS2 update the patch tables have to be rebuilt (see [Updating for a new CS2 build](#updating-for-a-new-cs2-build)).

## Download

Get the files from [Releases](../../releases):

| File | Contents |
|---|---|
| `CS2-128-Client-Launcher.zip` | `cs2_tick_launcher.exe`, `README.md`, `LICENSE`, `coverage_windows_1420.txt` |
| `CS2-128-Server-Launcher.zip` | `cs2_server_launcher.exe`, `plugin\CS2128Vote\` (the `!rtv` / `!rtg` plugin) and `plugin\CS2128Skins\` (the `!ws` skins plugin) ([source](server-plugin/)), `README.md`, `LICENSE`, `coverage_windows_1420.txt` |
| `CS2-128-Server-Linux-x86_64.tar.gz` | `cs2-server` (static x86-64 binary), `plugin/CS2128Vote/`, `plugin/CS2128Skins/`, `README.md`, `LICENSE`, `coverage_linux_1420.txt` |
| `CS2-128-Tick-Test-Kit.zip` | [test kit](tick-test/README.md): server and client configs, a results sheet and `ticktest_runner.exe` (automatic runs with screenshots and a comparison report) for comparing 64 vs 128 tick |
| `SHA256SUMS.txt` | SHA-256 of the files above |

Nothing needs installing. Each program is a single file with no dependencies (the Linux tool uses `curl`, `tar` and `unzip` for downloads); the server releases also carry the launchers' own plugin in a `plugin` folder, so keep that folder next to the program. The `coverage_*.txt` file counts what the patch changes by reason and lists every place it deliberately leaves alone, with the reason.

The exes are unsigned and edit game files, so SmartScreen and some antivirus tools may warn about them. You can [build them yourself](#building).

## Quick start

**Players (Windows)**
1. Unzip `CS2-128-Client-Launcher.zip` anywhere and run `cs2_tick_launcher.exe`.
2. Pick **128** (or 256) and click **Launch CS2**. It waits for Steam, patches the game, starts CS2 with `-insecure` and restores 64 tick when CS2 exits.
3. Join the server. Every player and the server must use the **same** tick rate.

**Windows server**
1. Unzip the whole `CS2-128-Server-Launcher.zip` (keep the `plugin` folder next to the exe) and run `cs2_server_launcher.exe`.
2. Pick a server folder (or one with existing server files) and click **Install / Update**.
3. **Install plugins** (MatchZy, Retakes + InstaDefuse, CS2-Deathmatch, K4-Arenas). Needed for every mode except plain CS2 rules, and for `!rtv` / `!rtg`.
4. Optional: add Steam Workshop maps on the **Maps** tab and tick which maps are in the vote.
5. Pick the mode and tick rate, click **Start**. The **Connect** tab shows what players type to join.

**Linux server**
```sh
tar xzf CS2-128-Server-Linux-x86_64.tar.gz
./cs2-server install                 # SteamCMD + server into ~/cs2-server
./cs2-server plugins                 # MatchZy, Retakes, Deathmatch, K4-Arenas (keep plugin/ next to cs2-server for !rtv / !rtg)
./cs2-server maps add https://steamcommunity.com/sharedfiles/filedetails/?id=<id> arenas   # optional Workshop maps
./cs2-server start --tick 128 --mode competitive --map de_mirage
```

## Server game modes

Both server tools have the same modes. Only the plugins a mode needs are loaded; the rest are switched off.

| Mode | What you get |
|---|---|
| Competitive / Wingman | [MatchZy](https://github.com/shobhit-pathak/MatchZy): ready-up, knife round, pauses; matches can be loaded from the Match tab |
| Practice | MatchZy practice mode (`.prac`) |
| Retakes | [Retakes](https://github.com/B3none/cs2-retakes) with [InstaDefuse](https://github.com/B3none/cs2-instadefuse) |
| Deathmatch | [CS2-Deathmatch](https://github.com/NockyCZ/CS2-Deathmatch) on Valve's Deathmatch rules; expert bots fill the free slots. **AK-47 + Desert Eagle only**, no buy menu, **infinite ammo**, no healthshots / Zeus / grenades |
| 1v1 Arenas | [K4-Arenas](https://github.com/KitsuneLab-Development/K4-Arenas) ladder with expert bots in empty arenas; needs an `am_` Workshop map. **AK-47 + Desert Eagle** every round, **infinite ammo** |

**Maps.** Add Steam Workshop maps per game mode (Maps tab / `cs2-server maps add`). The server's own maps are listed for every mode they fit; ticked maps are in the vote. A map given as a number (a Workshop ID) loads from the Workshop in any mode.

**`!rtv` and `!rtg`** (the launchers' own plugin, [CS2128Vote](server-plugin/)), with the CS:GO Legacy Server Pack's rules: when 60 % of the players type `!rtv`, everyone votes for the next map of the current mode; `!rtg` votes for another game mode, then a map for it, and the launcher restarts the server in that mode (players reconnect after about a minute). Never during a live competitive / wingman match.

**Skins: `!ws`** (the launchers' second plugin, [CS2128Skins](server-plugin/#cs2128skins)): weapon skins, knives, gloves, agents, stickers and name tags from in-game menus, 9 one-click preset sets (`!presets`) and the CS:GO pack's `!gen` gen codes, saved for each player. On by default, switchable off in both launchers. For your own LAN / `-insecure` server only: Valve's rules don't allow servers to show items players don't own, and a GSLT can be banned for it. [Commands](server-launcher/README.md#skins-ws).

Infinite ammo doesn't use `sv_cheats` (that would unlock noclip and other cheats for everyone): the plugin unlocks only `sv_infinite_ammo`, and only in Deathmatch and 1v1 Arenas.

Each program's README has the full details: [Client Launcher](game-launcher/README.md), [Server Launcher](server-launcher/README.md), [Linux Server](linux-server/README.md).

## Check it's working

CS2 has a console command that shows the real timing of your connection:

```
cl_ticktiming print
```

1. Enable the console, if you haven't already: **Settings → Game → Enable Developer Console (~) → Yes**.
2. Join the patched server, open the console with **`~`** and run `cl_ticktiming print`.
3. Find the line **`FirstInput -> NetSend`**. It's roughly one tick minus half a frame:

| Tick rate | 1 tick | `FirstInput -> NetSend` |
|---|---|---|
| 64 (stock) | 15.6 ms | a bit under 15.6 ms (e.g. ~14–15 ms) |
| **128** | **7.8 ms** | **a bit under 7.8 ms** (e.g. ~6–7 ms) |
| 256 | 3.9 ms | a bit under 3.9 ms (e.g. ~3 ms) |

Default (64 Tick)

<img width="891" height="323" alt="64" src="https://github.com/user-attachments/assets/3534a37d-98ed-4524-a848-cf618a9ebcbd" />

Patched (128 Tick)

<img width="896" height="313" alt="128" src="https://github.com/user-attachments/assets/e46b3392-6dc5-4488-a637-43c60254b09c" />

If it still shows about 15 ms, the game isn't at 128. Check the **Info** tab of both launchers (or `cs2-server tick`): the game and the server must both be patched to the same rate, and the server must have been started after patching. The server name also gets a `[128 tick]` tag.

## Test results: 64 vs 128

The [test kit](tick-test/README.md) runs the same tests at both rates on the same spots, by itself, and compares them. Results from two full runs on de_mirage (CS2 1.42.0.1, own LAN server). Full results: [tick-test/results/2026-11-29_mirage](tick-test/results/2026-11-29_mirage/README.md) · [video of the test](https://youtu.be/dlWceVU0ROQ).

| Measurement | 64 tick | 128 tick | Result |
|---|---|---|---|
| Input to network send (`cl_ticktiming`) | 14.5–14.7 ms | 6.8–7.2 ms | **halved**: the patch works |
| Standing jump height | 57.45 units | 57.46 units | the same |
| Crouch jump, eye peak | 53.85–53.88 units | 53.95–53.97 units | about 0.1 units higher; too small to matter |
| Slide after a counter-strafe | 54.3–55.9 units | 56.8–57.0 units | no reliable difference (spread larger than the gap) |
| Time until standing still | 150–162 ms | 168 ms | the same within the spread |

What this means: at 128 tick your input reaches the server about 7.5 ms sooner. How the game plays (jumps, movement, shooting, grenades) is the same, because CS2 already places those inputs between ticks (sub-tick).

The screenshots below are 64 tick on the left and 128 tick on the right, from the same spot and angle.

**First shot after a counter-strafe.** Ten shots, each straight after stopping with a counter-strafe, at a flat wall from top mid. The red boxes mark where each bullet hit (`sv_showimpacts`). Both rates put all ten in one tight group on the same spot: stopping is just as accurate at 64.

![First shot after a counter-strafe, 64 vs 128 tick](tick-test/results/2026-11-29_mirage/compare/firstshot.jpg)

**AK spray.** A full magazine without pulling down, same spot. The pattern climbs and then spreads sideways, in the same shape and size at both rates.

![AK spray, 64 vs 128 tick](tick-test/results/2026-11-29_mirage/compare/spray.jpg)

**Window smoke.** Valve's T-spawn jump-throw lineup, seen from above mid a few seconds after the throw. In CS:GO, jump-throws landed differently at 64 and 128; in CS2 the smoke lands in window at both.

![Window smoke landing, 64 vs 128 tick](tick-test/results/2026-11-29_mirage/compare/grenade1_land.jpg)

## Tick rates

| | 128 tick | 256 tick |
|---|---|---|
| Status | The recommended choice | Experimental |
| Server CPU / network vs stock | ~2× | ~4× |
| Time budget per tick | 7.8 ms | 3.9 ms (tight with 10 players, lots of utility or a slower CPU) |
| Client fps needed | above 128 | **above 256 at all times**, otherwise movement jitters |
| Timing precision (float `curtime`) | fine for ~9 h on one map | change map / restart every ~4–5 h |
| Gain | −7.8 ms vs 64 | only −3.9 ms more vs 128 |

The client and the server **must use the same tick rate**. Rates above 256 aren't offered: at 512 the per-tick budget is under 2 ms and time precision runs out within about 2 hours.

## How it works

### Why a patch

CS2 has no tick-rate setting. `-tickrate 128` and `sv_tickrate` do nothing on current builds; the rate is a **compile-time constant**. `engine2` even logs:

```
Server requested tick interval of %g, but we are compiled with fixed value of %g.
```

The tick interval (1/64 s = `0.015625`) and the rate (`64.0`) are baked into the engine, server and client libraries as float and double constants, used by hundreds of instructions. No plugin or config can change them.

### What the patch changes

The shared `64.0` / `0.015625` constants are **not** overwritten: unrelated code (sizes, grids, audio, image decoding) reads the same values. Instead each **tick-related instruction** is changed:

- **RIP-relative reads** (`mulss xmm0, [rip+…]` and similar) of 1/64 or 64.0 get a new displacement pointing at the patch's own constants: rate and 1/rate as float and double, written into unused int3 padding between functions.
- **Immediate stores** of the interval (`mov dword [..], 0x3C800000`) get the new interval.
- **Vector constants** (Linux only: clang turns some tick maths into vector instructions) point at a copy of the original constant with only the tick lanes replaced, in a 16-byte aligned slot.
- **One instruction edit** per platform silences the `cl_tickpacket_recvmargin_window … is too big` warning, which would otherwise be printed every tick at 128/256; the 256-command clamp right after it is kept.

Patched areas include `TIME_TO_TICKS` / `TICKS_TO_TIME`, the tick interval sent to clients, the client's "compiled with fixed value" check, the dedicated server's frame cap (`FilterTime`; without it ticks arrive in bunches), the per-command clock on server and client, lag compensation, prediction and interpolation timing, and the GOTV / HLTV tick rate and delay.

Switching between 128 and 256 only rewrites the new constants. Restoring puts the original file back.

| | Windows (`.dll`) | Linux (`.so`) |
|---|---|---|
| engine2 | 98 sites + 1 instruction edit | 141 sites + 1 instruction edit + 2 vector slots |
| server | 197 | 291 |
| client | 301 | 615 |
| constants per file | 4 (rate, 1/rate as float and double) | 4 |
| full list with reasons | [`docs/coverage_windows_1420.txt`](docs/coverage_windows_1420.txt) | [`docs/coverage_linux_1420.txt`](docs/coverage_linux_1420.txt) |

### How the sites were chosen

The tables were built by static analysis of the 1.42.0.1 files ([`tools/`](tools/)):

1. Every use of 1/64 and 64.0 is found: scalar, vector lanes, immediates.
2. Each use is classified from the surrounding instructions: `ticks → time` (int → float × 1/64), `time → ticks` (× 64 → int), getters returning the interval, interval stores, calls into float → int helpers, and same-function context.
3. Everything else was reviewed by hand with the strings its function uses (cvar names, log messages). It is left alone when it isn't about ticks: sizes in units, grids, networked-value ranges, physics, sprites, decals, image decoding, and the WebRTC voice processing in engine2 (echo canceller with 64-sample audio blocks).
4. The Linux decisions were cross-checked function by function against the reviewed Windows decisions.
5. Copies are patched at 128 and 256 by the real engine and checked independently: only the listed bytes change, the padding used was int3 before, every edited instruction decodes the same, and every redirected read now gets the new rate. Restoring gives back the originals byte for byte.

### Backups and restore

Before patching, each original file is backed up **outside the game folder**, with its SHA-256, timestamps and attributes:

| | Backups |
|---|---|
| Windows | `%LOCALAPPDATA%\CS2-128-tick\backup\<install>\` |
| Linux | `~/.local/share/cs2-128-tick/backup/<install>/` |

The patched file replaces the original with the same timestamps. Restore writes the original bytes back, restores timestamps and attributes (mode and times on Linux), checks the SHA-256 against the known build and only then deletes the backup. The game folder ends up exactly as it was. If Steam updates CS2 while it is patched, the new files are left alone and the old backup is discarded.

## Repository layout

| Path | What |
|---|---|
| [`engine/`](engine/) | Patch engine shared by all three programs: `tickpatch.h` (SHA-256, table lookup, buffer patcher), `tp_files.h` (Windows file layer), `tp_files_posix.h` (Linux file layer), the tables `sites_1420.h` (Windows) and `sites_linux.h` (Linux), and tests |
| [`game-launcher/`](game-launcher/) | Client Launcher (Win32, C) |
| [`server-launcher/`](server-launcher/) | Server Launcher (Win32, C) and its embedded PowerShell helper `cs2server.ps1` (SteamCMD, plugins, modes) |
| [`linux-server/`](linux-server/) | `cs2-server` (C) and its embedded shell helper `cs2server.sh` |
| [`server-plugin/`](server-plugin/) | The launchers' own CounterStrikeSharp plugins (C#, .NET 10): CS2128Vote (`!rtv` / `!rtg`, infinite ammo) and CS2128Skins (`!ws`) |
| [`tools/windows/`](tools/windows/README.md), [`tools/linux/`](tools/linux/README.md) | Analysis pipeline that generates and verifies the tables (Python, capstone) |
| [`tick-test/`](tick-test/README.md) | Test kit: configs, a results sheet and `ticktest_runner` (C, automatic runs with screenshots) for comparing 64 vs 128 tick |
| [`docs/`](docs/) | Coverage lists: every 1/64 / 64.0 use, patched or left alone, with the reason |
| `build.sh` / `build.bat` | Build, test and package |
| [`.github/workflows/build.yml`](.github/workflows/build.yml) | CI |

No Valve files are in this repository. The tables contain only file offsets, the 4 original bytes at each site (checked before writing) and the new values.

## Building

**Linux / WSL (everything):**
```sh
sudo apt install gcc gcc-mingw-w64-x86-64 zip
./build.sh package        # -> dist/release/: the three release files + SHA256SUMS.txt
```
`./build.sh windows`, `./build.sh linux` or `./build.sh test` builds just one part. The server plugins need the [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0) (`./build.sh plugin`); without it the server releases are packaged without them.

**Windows (MSYS2, Windows exes only):** install [MSYS2](https://www.msys2.org/), then in the UCRT64 shell `pacman -S mingw-w64-ucrt-x86_64-gcc`, and run `build.bat` (or `CROSS= ./build.sh windows`). Output: `dist\windows\`.

**GitHub Actions** builds everything on every push. The `release-files` artifact of a run holds exactly the files to upload to a release, plus `SHA256SUMS.txt`. Other jobs build the exes natively on Windows, run the Linux self-tests and test-install the real plugins on Linux. CI never publishes a release.

## Updating for a new CS2 build

When Valve updates CS2, the launchers refuse the new files (64 tick still works) until new tables are made:

1. Get the new files: `engine2.dll`, `server.dll`, `client.dll` from `game\bin\win64` and `game\csgo\bin\win64`. For Linux, get `libengine2.so`, `libserver.so` and `libclient.so` with `DepotDownloader -app 730 -os linux -filelist …` (no need for the whole server).
2. Run the pipeline: [`tools/windows`](tools/windows/README.md) generates `engine/sites_1420.h` and [`tools/linux`](tools/linux/README.md) generates `engine/sites_linux.h`; `coverage.py` in each folder regenerates the list in `docs/`. The reviewed decisions are in `overrides.json` / `overrides_linux.json` and keyed by address, so each one needs checking again on a new build.
3. Verify: `engine/test_engine.c` + `tools/windows/verify.py`, and `engine/test_linux_tables.c` + `tools/linux/elfverify.py`.
4. Rebuild and release.

## Known limitations

- **Experimental.** Some timing code may still assume 64 tick in ways static analysis can't see. If something feels off at 128, try 64 to compare.
- **Opponent movement:** if other players look choppy, check `cl_interp_ratio` (1 is a sensible value at 128 tick).
- **Clients need the patch too.** An unpatched client stays at 64 tick.
- **Linux:** the Linux tables are verified on the files, but have not yet been run on a live Linux server.

## License

MIT, see [LICENSE](LICENSE).

Skin data in `server-plugin/CS2128Skins/data/items.json` is generated from [ByMykel/CSGO-API](https://github.com/ByMykel/CSGO-API) (MIT). The skin function's byte signature is the one published by [cs2-WeaponPaints](https://github.com/Nereziel/cs2-WeaponPaints) (Nereziel); no WeaponPaints code is used.
