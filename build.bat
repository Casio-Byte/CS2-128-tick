@echo off
rem Build the two Windows exes with MSYS2 (UCRT64 or MINGW64): gcc and windres must be on PATH,
rem e.g. run from the "MSYS2 UCRT64" shell, or add C:\msys64\ucrt64\bin to PATH.
rem Output: dist\windows\cs2_tick_launcher.exe and cs2_server_launcher.exe
setlocal
cd /d "%~dp0"
if not exist dist\windows mkdir dist\windows
gcc -O2 -Wall -Wno-unused-function -Wno-format-truncation -Wl,--no-insert-timestamp -municode -mwindows -static -o dist\windows\cs2_tick_launcher.exe game-launcher\cs2_tick_launcher.c -lshlwapi -lcomctl32 -lshell32 -lole32 || goto :err
pushd server-launcher
windres server.rc -O coff -o server_res.o || (popd & goto :err)
popd
gcc -O2 -Wall -Wno-unused-function -Wno-format-truncation -Wl,--no-insert-timestamp -municode -mwindows -static -D_WIN32_WINNT=0x0A00 -o dist\windows\cs2_server_launcher.exe server-launcher\cs2_server_launcher.c server-launcher\server_res.o -lshlwapi -lole32 -lshell32 -lcomctl32 -lurlmon -lws2_32 -liphlpapi -lwininet || goto :err
del server-launcher\server_res.o
gcc -O2 -Wall -Wno-unused-function -Wno-format-truncation -Wl,--no-insert-timestamp -municode -static -o dist\windows\ticktest_runner.exe tick-test\runner\ticktest_runner.c -ld3d11 -ldxgi -lole32 -loleaut32 -lwindowscodecs -luuid -lshlwapi -lwinmm -lws2_32 || goto :err
echo built dist\windows\cs2_tick_launcher.exe, cs2_server_launcher.exe and ticktest_runner.exe
exit /b 0
:err
echo BUILD FAILED
exit /b 1
