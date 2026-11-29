# CS2 128-Tick Test Kit

A repeatable way to test the differences people usually notice between 64 and 128 tick: grenade lineups, jump height, movement, first-shot accuracy, spraying, peeking and latency. You run the same tests on the same server at 64 tick and at 128 (or 256), with the same spot and angle each time, and write the numbers in `results-template.csv`.

> [!WARNING]
> Your own LAN / `-insecure` test server only: the server config turns on `sv_cheats`.

## What's in the kit

| File | Where it goes | What it does |
|---|---|---|
| `cfg/ticktest.cfg` | server: `game\csgo\cfg\` (Linux: `game/csgo/cfg/`) | Endless round, respawn, free buying, infinite ammo, grenade trajectory preview and trail, bullet impacts, no bots |
| `cfg/ticktest_client.cfg` | your game: `<CS2>\game\csgo\cfg\` | Position / speed / jump height on screen (`cl_showpos 2`), fps, and keys: **F5** tick timing, **F6** print your spot, **F7** go back to the saved spot, **F8** rethrow the last grenade |
| `results-template.csv` | anywhere | One row per measurement, 3 runs at 64 and 3 at 128; opens in Excel / Google Sheets |

## Setup (once)

1. Copy `ticktest.cfg` to the server and `ticktest_client.cfg` to your game, as in the table.
2. Start the server at **64 tick** on the test map (any map works; use the same one for both rates). Use the Server Launcher, or on Linux `cs2-server start --tick 64 --rcon <password>`. Start it without plugins (Server Launcher: **Run without plugins**; Linux: `--noplugins`) so MatchZy doesn't change the round settings.
3. In the **server console**, run `exec ticktest`.
4. Join with the Client Launcher at the **same tick rate as the server**, open the console (`~`) and run `exec ticktest_client`. Then type `rcon_password <password>` so **F8** works. The Server Launcher shows the password under Connect → Show.
5. **Save your spots.** Stand where you want to test, press **F6**, and copy the `setpos … ; setang …` line it prints. Open `ticktest_client.cfg` and paste it into the `tt_spot` alias, then run `exec ticktest_client` again:
   ```
   alias "tt_spot" "setpos 1234.5 -567.8 -100.0;setang 2.5 90.0 0.0"
   ```
   **F7** now puts you on exactly that spot and angle. Add `tt_spot2`, `tt_spot3`… the same way if you test several lineups.
6. When the 64-tick runs are done, stop the server, start it again at **128**, relaunch CS2 at 128 with the Client Launcher, and repeat steps 3–4. Your spots stay in your client config.

**Run every test 3 times at each rate.** One-off differences are noise; the same difference in all 3 runs is real.

## The tests

### 0. Confirm the tick rate (do this first, every session)

Press **F5** (`cl_ticktiming print`) and read **`FirstInput -> NetSend`**: about 14–15 ms at 64 tick, 6–7 ms at 128, about 3 ms at 256. If it still shows ~15 ms at "128", the game or the server isn't patched, and the rest of the session is invalid.

### 1. Grenade lineups

*Commonly reported:* in CS:GO, lineups and jump-throws landed differently on 64 and 128. Valve says CS2 grenades behave the same at any tick rate, so this test checks whether that holds.

1. **F7** to your lineup spot.
2. Throw a smoke the way you normally would (standing, or a jump-throw with your own bind). The trajectory preview and the 8-second trail show the path. Press **F8** to throw the identical grenade again without moving.
3. Take a screenshot (F12 in Steam) with the trail visible, from a fixed viewpoint: a second saved spot that looks at the landing area.
4. At 64 tick, mark the landing point. At 128, compare it with the 64-tick screenshot. To measure the gap, stand on each landing point and press **F6**, then compare the two `setpos` X/Y values.

**Expect:** the same landing point if CS2's tick-independent grenades hold. A consistent offset means lineups learnt at 64 need relearning at 128. Jump-throws are the likeliest to differ.

### 2. Jump height

*Commonly reported:* 128 tick jumps feel "higher" and some jump spots only work at one rate.

1. Stand on flat ground. Read the jump height shown by `cl_showpos 2` after a **standing jump**, then after a **crouch jump** (jump + crouch at the top). Do 3 of each.
2. Try a known borderline jump-up (a box or ledge that is just reachable) 5 times and note how many succeed.

**Expect:** small or no differences in CS2. Note the numbers either way.

### 3. Movement: counter-strafing and bhop

*Commonly reported:* movement feels smoother and more responsive at 128.

1. **Counter-strafe:** hold A at full speed, tap D to stop, and read the speed in `cl_showpos` right after the tap. It should drop to 0 or near it. Do 5 tries and note how often it reaches 0.
2. **Bhop:** from a standing start, do 5 hops in a straight line and note the speed after the 5th.

**Expect:** a cleaner stop and a more consistent speed at 128. This is the test where the difference is most often felt.

### 4. First-shot accuracy after a counter-strafe

1. **F7** to a spot facing a flat wall about 10 m away, with a small decal or mark at head height.
2. Run, counter-strafe and shoot once (AK or M4), 10 times. `sv_showimpacts` shows where each shot landed.
3. Count the hits within a crosshair's width of the mark.

### 5. Spraying

*Commonly reported:* sprays feel more consistent at 128.

1. **F7** to the same wall spot. Spray a full AK magazine without compensating.
2. `sv_showimpacts` draws the impacts twice: where your client thought they hit and where the server put them (two colours). Screenshot both.
3. Note the largest gap between a client impact and its server impact. A smaller gap means the client and server agree better.

**Expect:** the pattern itself is the same; the client/server gap may shrink at 128.

### 6. Peeking and hit registration (needs 2 players)

*Commonly reported:* peeker's advantage is smaller and hits register more reliably at 128.

1. Player A holds an angle with an AWP or AK from a saved spot. Player B peeks the same corner at full speed, 10 times.
2. A shoots as soon as B appears. Count the shots that hit (kill feed, or the damage lines in the console).
3. Swap roles and repeat. Recording a demo (`record ticktest_64`, `stop`) lets you replay a peek slowly with `demo_timescale 0.25`.

### 7. Latency (optional)

Record the `cl_ticktiming print` lines (F5) 3 times per rate. If you have a click-to-photon tester (a light sensor on the screen and a mouse click), measure 20 shots per rate with the same fps cap.

### 8. Server load

While a few players move and shoot, note the server's CPU in Task Manager (Windows) or `top` (Linux). 128 tick roughly doubles server work and 256 roughly quadruples it. If the CPU is maxed, everything above is unreliable.

## Reading the results

- **Same in all 3 runs at both rates →** no difference for that test.
- **A consistent gap in all 3 runs →** a real 64 vs 128 difference. Note which way it goes.
- **Scattered numbers →** noise; repeat with more runs or keep the fps steady (cap it with `fps_max`).

Keep the fps above the tick rate the whole time (above 128 for 128 tick, above 256 for 256). Below that, movement and shooting tests show fps problems, not tick differences.
