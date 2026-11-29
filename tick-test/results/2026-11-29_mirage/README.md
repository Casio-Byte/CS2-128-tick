# Test results: 64 vs 128 tick on Mirage (29 Nov 2026)

Two complete runs with `ticktest_runner auto`, CS2 1.42.0.1, own LAN server (`-insecure`), de_mirage. Each run is 64 tick, then 128 tick, on the same spots: 3 readings for tick timing, 5 for jumps and strafes, 3 screenshots per shooting/grenade test.

| | 64 tick | 128 tick | Report |
|---|---|---|---|
| Run 1 | 04:46 | 04:51 | numbers and logs only (`run1/`) |
| Run 2 | 05:36 | 05:41 | [run2/report_64_vs_128.html](run2/report_64_vs_128.html) |

**Video of the test:** [youtu.be/dlWceVU0ROQ](https://youtu.be/dlWceVU0ROQ)

The HTML reports show every screenshot with its difference image; download the folder to open them (GitHub shows HTML as source).

## Numbers

| Measurement | Run | 64 tick | 128 tick | Difference | Verdict |
|---|---|---|---|---|---|
| Input to network send (`cl_ticktiming`) | 1 | 14.70 ± 0.10 ms | 7.20 ± 0.26 ms | −7.50 ms | consistent difference |
| | 2 | 14.50 ± 0.20 ms | 6.83 ± 0.21 ms | −7.67 ms | consistent difference |
| Standing jump height | 1 | 57.44 ± 0.01 u | 57.46 ± 0.00 u | +0.02 | no clear difference |
| | 2 | 57.45 ± 0.01 u | 57.46 ± 0.00 u | +0.01 | no clear difference |
| Crouch jump, eye peak | 1 | 53.88 ± 0.06 u | 53.95 ± 0.10 u | +0.07 | no clear difference |
| | 2 | 53.85 ± 0.10 u | 53.97 ± 0.03 u | +0.12 | consistent difference |
| Slide after counter-strafe | 1 | 55.89 ± 0.49 u | 56.77 ± 0.38 u | +0.88 | consistent difference |
| | 2 | 54.28 ± 2.02 u | 56.96 ± 2.26 u | +2.68 | no clear difference |
| Samples until still (15 ms each) | 1 | 10.80 ± 0.45 | 11.20 ± 0.45 | +0.40 | no clear difference |
| | 2 | 10.00 ± 1.73 | 11.20 ± 1.64 | +1.20 | no clear difference |

"Consistent difference" = the means differ by more than twice their combined uncertainty. u = Hammer units.

**What the numbers say**
- **The patch works.** Input-to-send time halves at 128 in both runs (about 14.6 ms → 7 ms): the client really sends twice as often.
- **Jump height is the same.** Standing jumps differ by 0.01–0.02 units. The crouch-jump eye peak is about 0.1 units higher at 128 (consistent in run 2, not in run 1): far too small to change which boxes you can jump on.
- **Counter-strafing is not measurably different.** The slide after the stop is slightly longer at 128 in both runs (+0.9 and +2.7 units), but run 2's spread is larger than the difference, so it is not a reliable effect. The time to stand still is the same.

## Screenshots (64 left, 128 right)

**First shot after a counter-strafe** (10 shots, brick wall below Catwalk, face on). The impacts land in one tight group on the same spot at both rates.

![First shot, 64 vs 128](compare/firstshot.jpg)

**AK spray** (same wall, same spot). The pattern has the same shape and size at both rates.

![Spray, 64 vs 128](compare/spray.jpg)

**Window smoke landing** (T-spawn jump-throw, camera above mid; taken from run 1, where the smoke had bloomed). The smoke lands in window at both rates.

![Window smoke landing, 64 vs 128](compare/grenade1_land.jpg)

**Window smoke throw** (the throw position; the trajectory preview shows the same arc).

![Window smoke throw, 64 vs 128](compare/grenade1_throw.jpg)

In run 2 the landing screenshot was taken just before the smoke bloomed (only the trail is in window); both rates show the same trail. The spray difference images report 11–25 % of pixels changed: that comes from the view ending a fraction of a degree apart after the recoil (the whole picture shifts), not from a different pattern.

## Spots

| Test | Spot |
|---|---|
| Jump | A site |
| Counter-strafe, first shot, spray | `setpos -218.47 -495.48 -99.82; setang 0 -89.51 0` (top mid, face on to the brick wall below Catwalk) |
| Window smoke | `setpos 1422.95 -55.97 -167.97; setang -20.41 -168.49 0`, jump-throw (Valve's T-spawn lineup) |

## Files

- `run2/`: `64_…/` and `128_…/` (screenshots, `results.txt`, `run.log`), `diff_64_vs_128/` and the HTML report.
- `run1/`: `results.txt` and `run.log` for both rates (its screenshots are replaced by run 2's).
- `compare/`: the side-by-side images above.
