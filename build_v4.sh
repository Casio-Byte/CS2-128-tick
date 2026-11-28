#!/usr/bin/env bash
# Build the v4 tools.
#   ./build_v4.sh            -> windows + linux
#   ./build_v4.sh windows    -> dist/windows/cs2_tick_launcher.exe, cs2_server_launcher.exe
#   ./build_v4.sh linux      -> dist/linux/cs2-server   (static x86-64 binary)
#   ./build_v4.sh test       -> builds and runs the Linux patch-layer self-test
# Windows needs MinGW-w64: on Linux the cross compiler (gcc-mingw-w64-x86-64);
# on Windows MSYS2 (UCRT64 or MINGW64) with CROSS= (empty), e.g.  CROSS= ./build_v4.sh windows
# The patch engine (engine/) is compiled into every binary. No Valve files are needed to build.
set -euo pipefail
cd "$(dirname "$0")"
CROSS="${CROSS-x86_64-w64-mingw32-}"
WARN="-Wall -Wno-unused-function -Wno-format-truncation"

build_windows() {
  mkdir -p dist/windows
  "${CROSS}gcc" -O2 $WARN -municode -mwindows -static \
    -o dist/windows/cs2_tick_launcher.exe launcher/cs2_tick_launcher.c \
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
  sh linux/embed.sh linux/cs2server.sh cs2server_sh > linux/cs2server_sh.h
  "${CC:-gcc}" -O2 $WARN -Wextra -Wno-unused-parameter -static \
    -o dist/linux/cs2-server linux/cs2_server_linux.c
  echo "built dist/linux/cs2-server"
}

run_tests() {
  mkdir -p dist/test
  "${CC:-gcc}" -O2 $WARN -o dist/test/test_posix engine/test_posix.c
  t=$(mktemp -d); ./dist/test/test_posix "$t"
  sh -n linux/cs2server.sh && echo "cs2server.sh: syntax ok"
}

case "${1:-all}" in
  windows) build_windows ;;
  linux)   build_linux ;;
  test)    run_tests ;;
  all)     build_windows; build_linux ;;
  *) echo "usage: $0 [windows|linux|test|all]" >&2; exit 2 ;;
esac
# Windows engine self-test against the original 1.42.0.1 DLLs (not in git):
#   gcc -O2 -o test_engine engine/test_engine.c && ./test_engine /path/to/dlls
