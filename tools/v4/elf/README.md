# tools/v4/elf: Linux (ELF) analysis for the tick patch

Same method as the Windows tools one folder up, for the Linux dedicated-server libraries
(`libengine2.so`, `libserver.so`, `libclient.so`, CS2 1.42.0.1). Valve's files are not in git: run
the tools in a folder that has them.

| step | tool | output |
|---|---|---|
| find every use of 1/64 and 64.0 (scalar, vector lanes, immediates) | `elfscan.py lib*.so` | `<lib>.sites.json` |
| decide (same rules as Windows + stricter 64.0 check, WebRTC exclusion, reviewed overrides) | `elfpolicy.py lib*.so` | `<lib>.plan.json` |
| cross-check against the reviewed Windows decisions by string anchors | `CS2_WIN_DLLS=dir xcheck.py engine2 libengine2.so` | `<lib>.xcheck.txt` |
| review dump of skipped / patched sites with nearby strings | `review.py <lib> skip [why-filter]` | stdout |
| locate bundled third-party code (WebRTC, libyuv, ...) | `thirdparty.py linux <lib>` | stdout |
| generate `engine/sites_linux.h` | `elfgen.py` | header + `<lib>.pads.json` |
| verify copies patched by the real engine (`engine/test_linux_tables.c`) | `elfverify.py` | stdout |

`overrides_linux.json` holds every reviewed decision with its reason (and the Windows site it
matches, where there is one). `strict.py`: a 64.0 only counts as `time * rate` when it is a factor,
not an offset, a range bound or a call argument (networked-variable quantisation ranges).
