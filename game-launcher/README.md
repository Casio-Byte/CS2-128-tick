# CS2 128-Tick Client Launcher 1.0

Windows launcher for players: patches your CS2 to 128 or 256 tick, starts it with `-insecure`, and puts the original files back when CS2 closes. The patch engine is built in; nothing else is needed.

> [!WARNING]
> LAN / `-insecure` servers only. Never join official Valve or VAC-secured servers while patched. The server must run the **same** tick rate.

Release file: `CS2-128-Client-Launcher.zip` (`cs2_tick_launcher.exe`, this README, `LICENSE`, `coverage_windows_1420.txt`).
Supported CS2 build: **1.42.0.1 (Nov 23 2026)**. Any other build is refused and your files are left untouched.

## Use

1. Unzip anywhere and run `cs2_tick_launcher.exe`. It finds CS2 through your Steam library folders.
2. Pick **128 tick** or **256 tick** and click **Launch CS2**. The launcher:
   - waits for Steam (and starts it if needed),
   - patches `engine2.dll`, `server.dll` and `client.dll`,
   - runs `steam.exe -applaunch 730 -insecure`,
   - watches the game's `cs2.exe` and warns if `-insecure` is missing,
   - restores 64 tick after CS2 exits. It waits 10 s in case CS2 relaunches itself, and retries while the DLLs are still locked.
3. Join your server. Check the rate with `cl_ticktiming print` (see below).

If the launcher is closed while CS2 runs, the next start restores 64 tick. **Restore 64 tick now** restores by hand.

Desktop shortcut that launches straight away: `cs2_tick_launcher.exe --launch 128` (or `256`).

## Info tab (tick-rate check)

**Check tick rate** shows:
- what rate the game DLLs are patched to, read from the files and their backups;
- whether a patched session is active;
- while CS2 runs, its real command line and whether `-insecure` is on.

It also explains the in-game check. In the console run `cl_ticktiming print` and look at **`FirstInput -> NetSend`**: about 14–15 ms at 64 tick, 6–7 ms at 128, about 3 ms at 256. About 15 ms on a 128/256 server means the game isn't at the same rate as the server. Servers from the Server Launcher show their rate in the server name, e.g. `[128 tick]`.

## Backups: nothing is left in the CS2 folder

Before patching, each original DLL is backed up to `%LOCALAPPDATA%\CS2-128-tick\backup\<install>\`. The backup keeps the bytes, SHA-256, created / modified / accessed times and attributes. The patched DLL keeps the original timestamps.

On restore, the original bytes, timestamps and attributes are put back. The SHA-256 is checked against the original CS2 build, and only then is the backup deleted, so the CS2 folder is exactly as it was. Backups left next to the DLLs by the old `cs2_128tick.exe` patcher (`.orig64` / `.tickpatch`) are used for restore and then removed. If Steam updates CS2 while it is patched, the new files are left alone and the old backup is discarded.

## Freeze detection

While CS2 runs, the launcher checks every 2 s that the game window responds. If CS2 stays frozen for about 15 s, it writes a small dump to `%LOCALAPPDATA%\CS2-128-tick\freezes\cs2_freeze_<date>_<time>.dmp` and logs where the main thread is stuck (DLL + offset and the calls above it). Keep that file if you want the freeze analysed.

## What it patches

609 edits on CS2 1.42.0.1:
- **engine2:** 98 sites plus 1 instruction edit, which silences the `cl_tickpacket_recvmargin_window` warning.
- **server:** 197 sites.
- **client:** 301 sites.
- **Constants:** 4 per DLL (rate and 1/rate, float and double), written into int3 padding.

Tick-related reads of 1/64 and 64.0 are pointed at the new constants, and interval stores get the new interval. Every other use is left alone with its reason listed in `coverage_windows_1420.txt`. See the [main README](../README.md#how-it-works) for how it works.

## Files

| | |
|---|---|
| Log | `%LOCALAPPDATA%\CS2-128-tick\launcher.log` |
| Backups | `%LOCALAPPDATA%\CS2-128-tick\backup\` |
| Freeze dumps | `%LOCALAPPDATA%\CS2-128-tick\freezes\` |

## Build

From the repository root: `./build.sh windows` (MinGW-w64 cross compiler) or `build.bat` (MSYS2). Output: `dist/windows/cs2_tick_launcher.exe`.
