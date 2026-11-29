# tools/windows: analysis pipeline for the Windows tables

Generates and checks [`engine/sites_1420.h`](../../engine/sites_1420.h) from CS2's `engine2.dll`, `server.dll` and `client.dll`. Valve's files are not in git: run the tools in a folder that has them (named `engine2.dll`, `server.dll`, `client.dll`).

Needs Python 3 with `pip install pefile capstone numpy`.

| Step | Command | Output |
|---|---|---|
| 1. Find and classify every use of 1/64 and 64.0 | `python ctx.py engine2.dll` (and `server.dll`, `client.dll`) | `<dll>.sites.json` |
| 2. Decide what to patch (rules + reviewed `overrides.json`) | `python policy.py engine2.dll server.dll client.dll` | `<dll>.plan.json` |
| 3. Review aids | `helpers.py engine2 server client` (64.0 that reaches a float→int helper), `helpers2.py` (follow a skipped 64.0 through its function), `skipctx.py engine2 …` (strings around every skipped site), `xref.py <dll> <string>…` (code that uses a string), `scan.py <dll>` (raw constant map) | text / json |
| 4. Generate the table | `python gen_table.py` | `../../engine/sites_1420.h` |
| 5. Patch copies with the real engine | `gcc -O2 -o test_engine ../../engine/test_engine.c && ./test_engine .` | `<name>.128.dll`, `<name>.256.dll` |
| 6. Verify independently | `python verify.py` | must report bad 0 / stray 0 (8 stray bytes in server and client are known unused constant slots) |
| 7. Coverage list | `python coverage.py` | `../../docs/coverage_windows_1420.txt` |

`overrides.json` holds every decision made by hand, with its reason, keyed by address (`patch` / `skip` per DLL). Addresses change with every CS2 build, so each entry has to be found and checked again on a new build, using its reason and the strings around it.

`gen_table.py` also adds the reviewed raw instruction edit (engine2 `0x6145b`: skip the `cl_tickpacket_recvmargin_window` warning, keep the clamp) and picks the constant slots in int3 padding outside every `.pdata` function and base relocation.
