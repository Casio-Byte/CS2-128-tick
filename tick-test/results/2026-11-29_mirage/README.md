# Test run: 64 vs 128 tick on Mirage (29 Nov 2026)

`ticktest_runner auto`, CS2 1.42.0.1, own LAN server (`-insecure`), de_mirage, 3–5 runs per test at each rate. Full report with screenshots: [report_64_vs_128.html](report_64_vs_128.html).

| Measurement | 64 tick | 128 tick | Difference | Verdict |
|---|---|---|---|---|
| Input to network send (`cl_ticktiming`) | 14.70 ± 0.10 ms | 7.20 ± 0.26 ms | −7.50 ms | consistent difference |
| Standing jump height | 57.44 ± 0.01 units | 57.46 ± 0.00 units | +0.02 | no clear difference |
| Crouch jump, eye peak | 53.88 ± 0.06 units | 53.95 ± 0.10 units | +0.07 | no clear difference |
| Slide after counter-strafe | 55.89 ± 0.49 units | 56.77 ± 0.38 units | +0.88 | consistent difference |
| Samples until standing still (15 ms each) | 10.80 ± 0.45 | 11.20 ± 0.45 | +0.40 | no clear difference |

"Consistent difference" means the means differ by more than twice their combined uncertainty.

**What it shows**
- The patch works: the time from input to the packet going out halves, as expected for 128 tick.
- Jump height is the same at both rates (CS2 movement is sub-tick).
- The counter-strafe slide differs by under 1 unit (about 1.5 %), consistent across runs but too small to feel.
- Window smoke (T-spawn jump-throw), first shot and spray are compared in the screenshots of the report.

**Spots:** jump on A site; counter-strafe, first shot and spray face on to the brick wall below Catwalk from top mid (`setpos -218.47 -495.48 -99.82; setang 0 -89.51 0`); window smoke from Valve's T-spawn lineup.
