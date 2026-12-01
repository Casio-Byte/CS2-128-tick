#!/usr/bin/env bash
# Build the CS2 128/256 tick tools.
#
#   ./build.sh            windows + linux
#   ./build.sh windows    dist/windows/cs2_tick_launcher.exe, cs2_server_launcher.exe, ticktest_runner.exe
#   ./build.sh linux      dist/linux/cs2-server   (static x86-64 binary)
#   ./build.sh test       self-test of the Linux patch layer (no Valve files needed)
#   ./build.sh plugin     dist/plugin/CS2128Vote/CS2128Vote.dll (!rtv / !rtg; needs the .NET 10 SDK)
#   ./build.sh package    windows + linux + test, then the release files in dist/release/:
#                           CS2-128-Client-Launcher.zip
#                           CS2-128-Server-Launcher.zip
#                           CS2-128-Server-Linux-x86_64.tar.gz
#                           CS2-128-Tick-Test-Kit.zip
#                           SHA256SUMS.txt
#
# Windows exes need MinGW-w64: on Linux the cross compiler (apt install gcc-mingw-w64-x86-64);
# on Windows use build.bat (MSYS2), or from an MSYS2 shell:  CROSS= ./build.sh windows
# The patch engine (engine/) is compiled into every binary. No Valve files are needed to build.
set -euo pipefail
cd "$(dirname "$0")"
CROSS="${CROSS-x86_64-w64-mingw32-}"
WARN="-Wall -Wno-unused-function -Wno-format-truncation"
# reproducible output: no link timestamps in the exes, fixed file times in the archives
NOTS="-Wl,--no-insert-timestamp"
REPO_URL="${REPO_URL:-https://github.com/Casio-Byte/CS2-128-tick}"
EPOCH="${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct 2>/dev/null || echo 1764374400)}"

build_windows() {
  mkdir -p dist/windows
  "${CROSS}gcc" -O2 $WARN $NOTS -municode -mwindows -static \
    -o dist/windows/cs2_tick_launcher.exe game-launcher/cs2_tick_launcher.c \
    -lshlwapi -lcomctl32 -lshell32 -lole32
  echo "built dist/windows/cs2_tick_launcher.exe"
  ( cd server-launcher && "${CROSS}windres" server.rc -O coff -o server_res.o )
  "${CROSS}gcc" -O2 $WARN $NOTS -municode -mwindows -static -D_WIN32_WINNT=0x0A00 \
    -o dist/windows/cs2_server_launcher.exe server-launcher/cs2_server_launcher.c server-launcher/server_res.o \
    -lshlwapi -lole32 -lshell32 -lcomctl32 -lurlmon -lws2_32 -liphlpapi -lwininet
  rm -f server-launcher/server_res.o
  echo "built dist/windows/cs2_server_launcher.exe"
  "${CROSS}gcc" -O2 $WARN $NOTS -municode -static \
    -o dist/windows/ticktest_runner.exe tick-test/runner/ticktest_runner.c \
    -ld3d11 -ldxgi -lole32 -loleaut32 -lwindowscodecs -luuid -lshlwapi -lwinmm -lws2_32
  echo "built dist/windows/ticktest_runner.exe"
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

# !rtv / !rtg CounterStrikeSharp plugin (C#). Needs the .NET 10 SDK; GitHub Actions builds it for the releases.
build_plugin() {
  if ! command -v dotnet >/dev/null; then
    if [ -f dist/plugin/CS2128Vote/CS2128Vote.dll ]; then echo "dotnet not found - using the existing dist/plugin/CS2128Vote"; return 0; fi
    if [ "${REQUIRE_PLUGIN:-0}" = 1 ]; then echo "dotnet (the .NET 10 SDK) is needed to build the !rtv / !rtg plugin" >&2; exit 1; fi
    echo "dotnet not found - the server releases are packaged without the !rtv / !rtg plugin" >&2; return 0
  fi
  rm -rf dist/plugin/CS2128Vote
  dotnet build server-plugin/CS2128Vote/CS2128Vote.csproj -c Release -nologo -v q -p:ContinuousIntegrationBuild=true -o dist/plugin/CS2128Vote.build
  mkdir -p dist/plugin/CS2128Vote; cp dist/plugin/CS2128Vote.build/CS2128Vote.dll dist/plugin/CS2128Vote/; rm -rf dist/plugin/CS2128Vote.build
  echo "built dist/plugin/CS2128Vote/CS2128Vote.dll"
}

# README for a release file: links into the repo become links to GitHub, the coverage list is next to it
release_readme() { # src.md coverage-file dest.md
  local dir; dir=$(dirname "$1")
  sed -e "s#](\.\./docs/$2)#]($2)#g" \
      -e "s#](\.\./\([^)]*\))#](${REPO_URL}/blob/main/\1)#g" \
      -e "s#](\([A-Za-z_][^):]*\.md\)\(\#[^)]*\)\{0,1\})#](${REPO_URL}/blob/main/${dir}/\1\2)#g" "$1" > "$3"
}

# release files: the program, its README, the coverage list and the licence
package() {
  local out=dist/release st
  rm -rf "$out" dist/stage; mkdir -p "$out"
  st=dist/stage/client;  mkdir -p "$st"
  cp dist/windows/cs2_tick_launcher.exe LICENSE docs/coverage_windows_1420.txt "$st/"
  release_readme game-launcher/README.md coverage_windows_1420.txt "$st/README.md"
  st=dist/stage/server;  mkdir -p "$st"
  cp dist/windows/cs2_server_launcher.exe LICENSE docs/coverage_windows_1420.txt "$st/"
  release_readme server-launcher/README.md coverage_windows_1420.txt "$st/README.md"
  st=dist/stage/linux;   mkdir -p "$st"
  cp dist/linux/cs2-server LICENSE docs/coverage_linux_1420.txt "$st/"
  release_readme linux-server/README.md coverage_linux_1420.txt "$st/README.md"
  local plug=()
  if [ -f dist/plugin/CS2128Vote/CS2128Vote.dll ]; then
    for st in dist/stage/server dist/stage/linux; do mkdir -p "$st/plugin/CS2128Vote"; cp dist/plugin/CS2128Vote/CS2128Vote.dll "$st/plugin/CS2128Vote/"; done
    plug=(plugin plugin/CS2128Vote plugin/CS2128Vote/CS2128Vote.dll)
  fi
  st=dist/stage/testkit; mkdir -p "$st/cfg"
  cp tick-test/cfg/ticktest.cfg tick-test/cfg/ticktest_client.cfg "$st/cfg/"; cp tick-test/results-template.csv LICENSE dist/windows/ticktest_runner.exe "$st/"
  release_readme tick-test/README.md none "$st/README.md"
  find dist/stage -exec touch -h -d "@$EPOCH" {} +
  command -v zip >/dev/null || { echo "zip is not installed" >&2; exit 1; }
  ( cd dist/stage/client && TZ=UTC zip -qX "../../release/CS2-128-Client-Launcher.zip" LICENSE README.md coverage_windows_1420.txt cs2_tick_launcher.exe )
  ( cd dist/stage/server && TZ=UTC zip -qX "../../release/CS2-128-Server-Launcher.zip" LICENSE README.md coverage_windows_1420.txt cs2_server_launcher.exe "${plug[@]}" )
  ( cd dist/stage/testkit && TZ=UTC zip -qX "../../release/CS2-128-Tick-Test-Kit.zip" LICENSE README.md cfg cfg/ticktest.cfg cfg/ticktest_client.cfg results-template.csv ticktest_runner.exe )
  tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$EPOCH" -cf - -C dist/stage/linux . | gzip -9n > "$out/CS2-128-Server-Linux-x86_64.tar.gz"
  ( cd "$out" && sha256sum CS2-128-* > SHA256SUMS.txt && cat SHA256SUMS.txt )
  rm -rf dist/stage
  echo "release files in $out/"
}

case "${1:-all}" in
  windows) build_windows ;;
  linux)   build_linux ;;
  test)    run_tests ;;
  plugin)  build_plugin ;;
  package) build_windows; build_linux; run_tests; build_plugin; package ;;
  all)     build_windows; build_linux ;;
  *) echo "usage: $0 [windows|linux|test|package|all]" >&2; exit 2 ;;
esac
# Patch-table checks against the real CS2 1.42.0.1 files (not in git) - see tools/windows and tools/linux:
#   gcc -O2 -o test_engine engine/test_engine.c && ./test_engine <dir with the .dll files>
#   gcc -O2 -o test_linux_tables engine/test_linux_tables.c && ./test_linux_tables <dir with the .so files>
