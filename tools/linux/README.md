# tools/linux: analysis pipeline for the Linux tables

Generates and checks [`engine/sites_linux.h`](../../engine/sites_linux.h) from the Linux dedicated-server libraries (`libengine2.so`, `libserver.so`, `libclient.so`), with the same method as [`tools/windows`](../windows/README.md). Valve's files are not in git: run the tools in a folder that has them.

Needs Python 3 with `pip install pyelftools capstone numpy` (`xcheck.py` and `thirdparty.py win` also need `pefile` and the Windows DLLs with their `.plan.json`, in the folder given by `CS2_WIN_DLLS`).

Getting only these three files (no full server download): `DepotDownloader -app 730 -os linux -filelist files.txt -dir out`, with `files.txt` containing `regex:.*linuxsteamrt64[\\/]lib(engine2|server|client)\.so$`.

| step | tool | output |
|---|---|---|
| find every use of 1/64 and 64.0 (scalar, vector lanes, immediates) | `elfscan.py lib*.so` | `<lib>.sites.json` |
| decide (same rules as Windows + stricter 64.0 check, WebRTC exclusion, reviewed overrides) | `elfpolicy.py lib*.so` | `<lib>.plan.json` |
| cross-check against the reviewed Windows decisions by string anchors | `CS2_WIN_DLLS=dir xcheck.py engine2 libengine2.so` | `<lib>.xcheck.txt` |
| review dump of skipped / patched sites with nearby strings | `review.py <lib> skip [why-filter]` | stdout |
| locate bundled third-party code (WebRTC, libyuv, ...) | `thirdparty.py linux <lib>` | stdout |
| generate `engine/sites_linux.h` | `elfgen.py` | header + `<lib>.pads.json` |
| patch copies with the real engine | `gcc -O2 -o t ../../engine/test_linux_tables.c && ./t .` | `<lib>.128.so`, `<lib>.256.so` |
| verify them independently | `elfverify.py` | must end with `ALL OK` |
| coverage list | `coverage.py` | `../../docs/coverage_linux_1420.txt` |

`overrides_linux.json` holds every reviewed decision with its reason (and the Windows site it
matches, where there is one). `strict.py`: a 64.0 only counts as `time * rate` when it is a factor,
not an offset, a range bound or a call argument (networked-variable quantisation ranges).
