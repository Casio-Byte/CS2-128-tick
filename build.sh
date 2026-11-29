#!/usr/bin/env bash
# Build the CS2 128/256 tick tools.
#
#   ./build.sh            windows + linux
#   ./build.sh windows    dist/windows/cs2_tick_launcher.exe, cs2_server_launcher.exe
#   ./build.sh linux      dist/linux/cs2-server   (static x86-64 binary)
#   ./build.sh test       self-test of the Linux patch layer (no Valve files needed)
#   ./build.sh package    windows + linux + test, then the release files in dist/release/:
#                           CS2-128-Client-Launcher.zip
#                           CS2-128-Server-Launcher.zip
#                           CS2-128-Server-Linux-x86_64.tar.gz
#                           SHA256SUMS.txt
#
# Windows exes need MinGW-w64: on Linux the cross compiler (apt install gcc-mingw-w64-x86-64);
# on Windows use build.bat (MSYS2), or from an MSYS2 shell:  CROSS= ./build.sh windows
# The patch engine (engine/) is compiled into every binary. No Valve files are needed to build.
set -euo pipefail
cd "$(dirname "$0")"
CROSS="${CROSS-x86_64-w64-mingw32-}"
WARN="-Wall -Wno-unused-function -Wno-format-truncation"

build_windows() {
  mkdir -p dist/windows
  "${CROSS}gcc" -O2 $WARN -municode -mwindows -static \
    -o dist/windows/cs2_tick_launcher.exe game-launcher/cs2_tick_launcher.c \
    -lshlwapi -lcomctl32 -lshell32 -lole32
  echo "built dist/windows/cs2_tick_launcher.exe"
  ( cd server-launcher && "${CROSS}windres" server.rc -O coff -o server_res.o )
  "${CROSS}gcc" -O2 $WARN -municode -mwindows -static -D_WIN32_WINNT=0x0A00 \
    -o dist/windows/cs2_server_launcher.exe server-launcher/cs2_server_launcher.c server-launcher/server_res.o \
    -lshlwapi -lole32 -lshell32 -lcomctl32 -lurlmon -lws2_32 -liphlpapi -lwininet
  rm -f server-launcher/server_res.o
  echo "built dist/windows/cs2_server_launcher.exe"
}

build_linux() {
  mkdir -p dist/linux
  sh linux-server/embed.sh linux-server/cs2server.sh cs2server_sh > linux-server/cs2server_sh.h
  "${CC:-gcc}" -O2 $WARN -Wextra -Wno-unused-parameter -static \
    -o dist/linux/cs2-server linux-server/cs2_server_linux.c
  echo "built dist/linux/cs2-server"
}

run_tests() {
  mkdir -p dist/test
  "${CC:-gcc}" -O2 $WARN -o dist/test/test_posix engine/test_posix.c
  t=$(mktemp -d); ./dist/test/test_posix "$t"; rm -rf "$t"
  sh -n linux-server/cs2server.sh && echo "cs2server.sh: syntax ok"
}

# release files: the program, its README, the coverage list and the licence
package() {
  local out=dist/release st
  rm -rf "$out" dist/stage; mkdir -p "$out"
  st=dist/stage/client;  mkdir -p "$st"
  cp dist/windows/cs2_tick_launcher.exe game-launcher/README.md LICENSE docs/coverage_windows_1420.txt "$st/"
  st=dist/stage/server;  mkdir -p "$st"
  cp dist/windows/cs2_server_launcher.exe server-launcher/README.md LICENSE docs/coverage_windows_1420.txt "$st/"
  st=dist/stage/linux;   mkdir -p "$st"
  cp dist/linux/cs2-server linux-server/README.md LICENSE docs/coverage_linux_1420.txt "$st/"
  command -v zip >/dev/null || { echo "zip is not installed" >&2; exit 1; }
  ( cd dist/stage/client && zip -qX "../../release/CS2-128-Client-Launcher.zip" ./* )
  ( cd dist/stage/server && zip -qX "../../release/CS2-128-Server-Launcher.zip" ./* )
  tar --owner=0 --group=0 -czf "$out/CS2-128-Server-Linux-x86_64.tar.gz" -C dist/stage/linux .
  ( cd "$out" && sha256sum CS2-128-* > SHA256SUMS.txt && cat SHA256SUMS.txt )
  rm -rf dist/stage
  echo "release files in $out/"
}

case "${1:-all}" in
  windows) build_windows ;;
  linux)   build_linux ;;
  test)    run_tests ;;
  package) build_windows; build_linux; run_tests; package ;;
  all)     build_windows; build_linux ;;
  *) echo "usage: $0 [windows|linux|test|package|all]" >&2; exit 2 ;;
esac
# Patch-table checks against the real CS2 1.42.0.1 files (not in git) - see tools/windows and tools/linux:
#   gcc -O2 -o test_engine engine/test_engine.c && ./test_engine <dir with the .dll files>
#   gcc -O2 -o test_linux_tables engine/test_linux_tables.c && ./test_linux_tables <dir with the .so files>
