/*
 * ticktest_runner - CS2 128-Tick test kit, automatic runs with screenshots.
 *
 * Drives CS2 the way a player would, without hooks or memory access:
 *   - key presses (SendInput) on keypad keys bound by ticktest_auto.cfg; one of them runs
 *     "exec tt_cmd", so any console command is written to cfg\tt_cmd.cfg and run with one key;
 *   - results are read back from CS2's console log (launch option -condebug): getpos lines,
 *     cl_ticktiming print, and an "echo" marker after every step to know it has run;
 *   - screenshots of the game window via DXGI desktop duplication, saved as JPEG (WIC).
 * Keys are only ever sent while CS2 is the foreground window; otherwise the run pauses.
 * Refuses to run unless CS2 was started with -insecure. LAN / -insecure servers only.
 *
 *   ticktest_runner setup                 write ticktest_auto.cfg into CS2's cfg folder
 *   ticktest_runner savespot <name>       save where you stand (5 s countdown) to ticktest_runner.ini
 *   ticktest_runner run [label] [tests]   run the tests; label defaults to the patched rate (64/128/256)
 *   ticktest_runner compare <A> <B>       HTML report: numbers, side-by-side and difference images
 *
 * Build: see ../../build.sh (x86_64-w64-mingw32-gcc ... -ld3d11 -ldxgi -lole32 -lwindowscodecs -luuid)
 */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <wchar.h>
#include "../../engine/tp_files.h"

#define RUNNER_VER L"1.0"
#define MAXL 8192

/* ------------------------------------------------------------------ output */
static FILE *g_log;
static void Log(const wchar_t *fmt, ...)
{
    wchar_t b[4096]; va_list a; va_start(a, fmt); _vsnwprintf(b, 4095, fmt, a); va_end(a); b[4095] = 0;
    SYSTEMTIME t; GetLocalTime(&t);
    wprintf(L"[%02d:%02d:%02d] %ls\n", t.wHour, t.wMinute, t.wSecond, b); fflush(stdout);
    if (g_log) { fwprintf(g_log, L"[%02d:%02d:%02d] %ls\n", t.wHour, t.wMinute, t.wSecond, b); fflush(g_log); }
}
static void Die(const wchar_t *msg) { Log(L"ERROR: %ls", msg); exit(1); }

static BOOL FileExists(const wchar_t *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static double NowMs(void) { static LARGE_INTEGER f; LARGE_INTEGER c; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / f.QuadPart; }

/* ------------------------------------------------------------------ CS2 install, process, window */
static wchar_t g_root[MAX_PATH], g_cfgdir[MAX_PATH], g_conlog[MAX_PATH], g_exedir[MAX_PATH], g_ini[MAX_PATH];

static BOOL RegStr(HKEY root, const wchar_t *key, const wchar_t *val, wchar_t *out, DWORD cch)
{
    DWORD sz = cch * sizeof(wchar_t), type;
    if (RegGetValueW(root, key, val, RRF_RT_REG_SZ, &type, out, &sz) != ERROR_SUCCESS) return FALSE;
    for (wchar_t *c = out; *c; c++) if (*c == L'/') *c = L'\\';
    return TRUE;
}
static BOOL CheckCs2Root(const wchar_t *root)
{
    wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls\\game\\bin\\win64\\engine2.dll", root); p[MAX_PATH - 1] = 0;
    return FileExists(p);
}
static BOOL FindCs2(wchar_t *root)
{
    wchar_t steam[MAX_PATH];
    if (!RegStr(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", steam, MAX_PATH)) return FALSE;
    wchar_t libs[16][MAX_PATH]; int nlib = 0;
    wcscpy(libs[nlib++], steam);
    wchar_t vdf[MAX_PATH]; _snwprintf(vdf, MAX_PATH, L"%ls\\steamapps\\libraryfolders.vdf", steam);
    FILE *f = _wfopen(vdf, L"rb");
    if (f) {
        char line[2048];
        while (fgets(line, sizeof line, f) && nlib < 16) {
            char *k = strstr(line, "\"path\""); if (!k) continue;
            char *q1 = strchr(k + 6, '"'); if (!q1) continue;
            char *q2 = strchr(q1 + 1, '"'); if (!q2) continue;
            *q2 = 0; char un[MAX_PATH * 2]; int j = 0;
            for (char *s = q1 + 1; *s && j < (int)sizeof un - 1; s++) { if (s[0] == '\\' && s[1] == '\\') s++; un[j++] = *s; }
            un[j] = 0; MultiByteToWideChar(CP_UTF8, 0, un, -1, libs[nlib], MAX_PATH); nlib++;
        }
        fclose(f);
    }
    for (int i = 0; i < nlib; i++) {
        wchar_t c[MAX_PATH]; _snwprintf(c, MAX_PATH, L"%ls\\steamapps\\common\\Counter-Strike Global Offensive", libs[i]); c[MAX_PATH - 1] = 0;
        if (CheckCs2Root(c)) { GetFullPathNameW(c, MAX_PATH, root, NULL); return TRUE; }
    }
    return FALSE;
}

static DWORD FindCs2Pid(void)
{
    DWORD found = 0; HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe = { sizeof pe };
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (!_wcsicmp(pe.szExeFile, L"cs2.exe")) { found = pe.th32ProcessID; break; }
    CloseHandle(snap); return found;
}

typedef LONG (NTAPI *NtQIP_t)(HANDLE, ULONG, PVOID, ULONG, PULONG);
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } USTR;
static BOOL GetCommandLineOf(DWORD pid, wchar_t *out, DWORD cch)
{
    NtQIP_t q = (NtQIP_t)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    if (!q) return FALSE;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return FALSE;
    ULONG need = 0; BOOL ok = FALSE; q(h, 60, NULL, 0, &need); if (!need) need = 65536;
    BYTE *buf = malloc(need);
    if (buf && q(h, 60, buf, need, &need) >= 0) {
        USTR *u = (USTR *)buf; DWORD n = u->Length / sizeof(wchar_t); if (n >= cch) n = cch - 1;
        memcpy(out, u->Buffer, n * sizeof(wchar_t)); out[n] = 0; ok = TRUE;
    }
    free(buf); CloseHandle(h); return ok;
}

typedef struct { DWORD pid; HWND w; } FindWin;
static BOOL CALLBACK FindGameWin(HWND w, LPARAM l)
{
    FindWin *f = (FindWin *)l; DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    if (pid != f->pid || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
    RECT r; GetWindowRect(w, &r); if (r.right - r.left < 320) return TRUE;
    f->w = w; return FALSE;
}
static HWND g_wnd; static DWORD g_pid;

/* finds CS2, checks -insecure / -condebug, sets paths */
static void Attach(BOOL needGame)
{
    if (!FindCs2(g_root)) Die(L"CS2 install not found through Steam.");
    _snwprintf(g_cfgdir, MAX_PATH, L"%ls\\game\\csgo\\cfg", g_root);
    _snwprintf(g_conlog, MAX_PATH, L"%ls\\game\\csgo\\console.log", g_root);
    if (!needGame) return;
    g_pid = FindCs2Pid();
    if (!g_pid) Die(L"CS2 is not running. Start it with the Client Launcher and join your test server first.");
    wchar_t cmd[8192] = L"";
    if (!GetCommandLineOf(g_pid, cmd, 8192)) Die(L"could not read CS2's command line.");
    _wcslwr(cmd);
    if (!wcsstr(cmd, L"-insecure")) Die(L"CS2 was not started with -insecure. This tool only runs on -insecure (LAN) sessions: start CS2 with the Client Launcher.");
    if (!wcsstr(cmd, L"-condebug")) Die(L"CS2 was not started with -condebug, so there is no console log to read results from.\n"
                                       L"         Add -condebug to CS2's launch options in Steam (CS2 > Properties > Launch options) and start it again.");
    FindWin fw = { g_pid, NULL }; EnumWindows(FindGameWin, (LPARAM)&fw);
    if (!fw.w) Die(L"CS2's window was not found.");
    g_wnd = fw.w;
}

/* ------------------------------------------------------------------ keys (keypad, scancodes) */
/* scancodes of the keypad keys bound by ticktest_auto.cfg */
#define K_EXEC  0x37   /* KP_MULTIPLY  exec tt_cmd */
#define K_POS   0x52   /* KP_INS       getpos      */
#define K_JUMP  0x4F   /* KP_END       +jump       */
#define K_DUCK  0x50   /* KP_DOWNARROW +duck       */
#define K_LEFT  0x4B   /* KP_LEFTARROW +moveleft   */
#define K_RIGHT 0x4D   /* KP_RIGHTARROW +moveright */
#define K_FWD   0x48   /* KP_UPARROW   +forward    */
#define K_FIRE  0x4C   /* KP_5         +attack     */
static const char *AUTO_CFG =
    "// ticktest_auto.cfg - written by ticktest_runner. Binds keypad keys used by the automatic test run.\n"
    "// Run once per CS2 session: exec ticktest_auto   (undo: exec ticktest_auto_off)\n"
    "bind \"KP_MULTIPLY\" \"exec tt_cmd\"\n"
    "bind \"KP_INS\" \"getpos\"\n"
    "bind \"KP_END\" \"+jump\"\n"
    "bind \"KP_DOWNARROW\" \"+duck\"\n"
    "bind \"KP_LEFTARROW\" \"+moveleft\"\n"
    "bind \"KP_RIGHTARROW\" \"+moveright\"\n"
    "bind \"KP_UPARROW\" \"+forward\"\n"
    "bind \"KP_5\" \"+attack\"\n"
    "cl_showpos 1\n"
    "echo \"ticktest_auto.cfg loaded - keypad keys are bound for ticktest_runner\"\n";
static const char *AUTO_OFF_CFG =
    "// ticktest_auto_off.cfg - removes the keypad binds of ticktest_auto.cfg\n"
    "unbind \"KP_MULTIPLY\"\nunbind \"KP_INS\"\nunbind \"KP_END\"\nunbind \"KP_DOWNARROW\"\nunbind \"KP_LEFTARROW\"\n"
    "unbind \"KP_RIGHTARROW\"\nunbind \"KP_UPARROW\"\nunbind \"KP_5\"\necho \"ticktest keypad binds removed\"\n";

static volatile LONG g_abort;
static void CheckAbort(void)
{
    if (GetAsyncKeyState(VK_PAUSE) & 0x8000) InterlockedExchange(&g_abort, 1);
    if (g_abort) { Log(L"Aborted (Pause key)."); exit(2); }
}
/* never send keys anywhere but CS2: wait until it is in front again */
static void EnsureFront(void)
{
    double t0 = NowMs(); BOOL said = FALSE;
    while (GetForegroundWindow() != g_wnd) {
        CheckAbort();
        if (!IsWindow(g_wnd)) Die(L"CS2's window is gone.");
        if (!said) { Log(L"Waiting for CS2 to be the window in front (click into the game)..."); said = TRUE; }
        if (NowMs() - t0 > 120000) Die(L"CS2 was not brought to the front within 2 minutes.");
        Sleep(200);
    }
    if (said) { Log(L"CS2 is in front again - continuing in 1 s."); Sleep(1000); }
}
static void KeyRaw(WORD sc, BOOL down)
{
    INPUT in = { 0 }; in.type = INPUT_KEYBOARD;
    in.ki.wScan = sc; in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &in, sizeof in);
}
static void Key(WORD sc, BOOL down) { EnsureFront(); KeyRaw(sc, down); }
static void Tap(WORD sc, int ms) { Key(sc, TRUE); Sleep(ms); KeyRaw(sc, FALSE); }
/* two key events in one SendInput call: e.g. jump down + attack up (jump-throw) */
static void Key2(WORD a, BOOL adown, WORD b, BOOL bdown)
{
    EnsureFront();
    INPUT in[2] = { 0 };
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wScan = a; in[0].ki.dwFlags = KEYEVENTF_SCANCODE | (adown ? 0 : KEYEVENTF_KEYUP);
    in[1].ki.wScan = b; in[1].ki.dwFlags = KEYEVENTF_SCANCODE | (bdown ? 0 : KEYEVENTF_KEYUP);
    SendInput(2, in, sizeof in[0]);
}
static void ReleaseAll(void)
{
    WORD k[] = { K_JUMP, K_DUCK, K_LEFT, K_RIGHT, K_FWD, K_FIRE };
    for (int i = 0; i < 6; i++) KeyRaw(k[i], FALSE);
}

/* ------------------------------------------------------------------ console log */
static LONGLONG g_logpos;
static void LogSync(void)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    g_logpos = GetFileAttributesExW(g_conlog, GetFileExInfoStandard, &a) ? ((LONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow : 0;
}
/* appends newly logged text to *buf; returns bytes read */
static int LogRead(char **buf, size_t *len)
{
    HANDLE h = CreateFileW(g_conlog, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    if (sz.QuadPart < g_logpos) g_logpos = 0;                       /* log was truncated (new session) */
    LONGLONG n = sz.QuadPart - g_logpos; if (n <= 0) { CloseHandle(h); return 0; }
    LARGE_INTEGER p; p.QuadPart = g_logpos; SetFilePointerEx(h, p, NULL, FILE_BEGIN);
    *buf = realloc(*buf, *len + (size_t)n + 1);
    DWORD got = 0; ReadFile(h, *buf + *len, (DWORD)n, &got, NULL); CloseHandle(h);
    *len += got; (*buf)[*len] = 0; g_logpos += got; return (int)got;
}

/* ------------------------------------------------------------------ commands through tt_cmd.cfg */
static int g_mark;
/* runs console commands and waits until CS2 has run them (echo marker in the log).
   Returns the console output produced (malloc'd, caller frees) or NULL on timeout. */
static char *Exec(const char *cmds, int timeoutMs)
{
    char path[MAX_PATH * 3]; wchar_t wp[MAX_PATH];
    _snwprintf(wp, MAX_PATH, L"%ls\\tt_cmd.cfg", g_cfgdir);
    WideCharToMultiByte(CP_UTF8, 0, wp, -1, path, sizeof path, NULL, NULL);
    int m = ++g_mark; char mark[64]; snprintf(mark, sizeof mark, "TTMARK_%d_%lu", m, GetTickCount());
    FILE *f = _wfopen(wp, L"wb"); if (!f) Die(L"cannot write cfg\\tt_cmd.cfg");
    fprintf(f, "%s\necho %s\n", cmds, mark); fclose(f);
    LogSync();
    Tap(K_EXEC, 25);
    char *buf = NULL; size_t len = 0; double t0 = NowMs();
    while (NowMs() - t0 < timeoutMs) {
        CheckAbort(); LogRead(&buf, &len);
        if (buf && strstr(buf, mark)) { *strstr(buf, mark) = 0; return buf; }
        Sleep(15);
    }
    free(buf); return NULL;
}
static void ExecOk(const char *cmds)
{
    char *o = Exec(cmds, 4000);
    if (!o) {
        Log(L"CS2 did not run the test commands (no marker in console.log after 4 s).");
        Die(L"Run  exec ticktest_auto  in CS2's console once (after  ticktest_runner setup), make sure the game was\n"
            L"         started with -condebug, and that you are in the game (not in a menu) on the server after  exec ticktest.");
    }
    free(o);
}

/* getpos lines "setpos x y z;setang p y r" */
typedef struct { double x, y, z, t; } Pos;
static int ParsePositions(const char *s, Pos *out, int max)
{
    int n = 0;
    for (const char *p = s; (p = strstr(p, "setpos ")) && n < max; p += 7) {
        double x, y, z;
        if (sscanf(p + 7, "%lf %lf %lf", &x, &y, &z) == 3) { out[n].x = x; out[n].y = y; out[n].z = z; out[n].t = 0; n++; }
    }
    return n;
}

/* ------------------------------------------------------------------ settings (ticktest_runner.ini) */
static BOOL Spot(const wchar_t *name, char *out, int cch)
{
    wchar_t w[512] = L""; GetPrivateProfileStringW(L"spots", name, L"", w, 512, g_ini);
    if (!w[0]) return FALSE;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cch, NULL, NULL); return TRUE;
}
static int Opt(const wchar_t *k, int def) { return GetPrivateProfileIntW(L"options", k, def, g_ini); }
static void OptStr(const wchar_t *k, const wchar_t *def, char *out, int cch)
{
    wchar_t w[256]; GetPrivateProfileStringW(L"options", k, def, w, 256, g_ini);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cch, NULL, NULL);
}
static void WriteDefaultIni(void)
{
    if (FileExists(g_ini)) return;
    FILE *f = _wfopen(g_ini, L"wb"); if (!f) return;
    fputs("; ticktest_runner.ini - spots and options for the automatic test run.\n"
          "; Save spots with:  ticktest_runner savespot <name>   (stand on the spot in CS2 during the countdown)\n"
          ";   jump      flat open ground (jump height)\n"
          ";   strafe    flat open ground with room left and right (counter-strafe)\n"
          ";   wall      facing a flat wall about 10 m away (spray and first shot)\n"
          ";   grenade1 .. grenade9   a lineup spot; grenadeN_view = where to look at the landing;\n"
          ";             grenadeN_throw = normal or jump (set by hand)\n"
          "[spots]\n\n"
          "[options]\n"
          "runs=3\n"
          "; seconds to wait between grenade runs (the smoke must be gone); 3 is enough if ent_fire clears it\n"
          "smoke_clear_wait=3\n"
          "; console command that switches to the smoke grenade\n"
          "grenade_select=slot8\n"
          "; counter-strafe tap length in ms\n"
          "strafe_tap_ms=80\n"
          "; JPEG quality 1-100\n"
          "jpeg_quality=90\n", f);
    fclose(f);
}

/* ------------------------------------------------------------------ screenshots (DXGI duplication + WIC) */
static ID3D11Device *g_dev; static ID3D11DeviceContext *g_ctx; static IDXGIOutputDuplication *g_dup;
static RECT g_outRect; static IWICImagingFactory *g_wic;

static BOOL DupInit(void)
{
    if (g_dup) { IDXGIOutputDuplication_Release(g_dup); g_dup = NULL; }
    if (!g_dev) {
        D3D_FEATURE_LEVEL fl;
        if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &g_dev, &fl, &g_ctx))) return FALSE;
    }
    IDXGIDevice *dd = NULL; IDXGIAdapter *ad = NULL;
    if (FAILED(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dd))) return FALSE;
    IDXGIDevice_GetAdapter(dd, &ad); IDXGIDevice_Release(dd);
    HMONITOR mon = MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST);
    IDXGIOutput *out = NULL; BOOL ok = FALSE;
    for (UINT i = 0; IDXGIAdapter_EnumOutputs(ad, i, &out) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_OUTPUT_DESC d; IDXGIOutput_GetDesc(out, &d);
        if (d.Monitor == mon) {
            IDXGIOutput1 *o1 = NULL;
            if (SUCCEEDED(IDXGIOutput_QueryInterface(out, &IID_IDXGIOutput1, (void **)&o1))) {
                if (SUCCEEDED(IDXGIOutput1_DuplicateOutput(o1, (IUnknown *)g_dev, &g_dup))) { g_outRect = d.DesktopCoordinates; ok = TRUE; }
                IDXGIOutput1_Release(o1);
            }
        }
        IDXGIOutput_Release(out);
        if (ok) break;
    }
    IDXGIAdapter_Release(ad);
    return ok;
}

static BOOL SaveJpeg(const wchar_t *path, const BYTE *bgra, int w, int h, int stride, int quality)
{
    IWICStream *st = NULL; IWICBitmapEncoder *enc = NULL; IWICBitmapFrameEncode *fr = NULL; IPropertyBag2 *props = NULL;
    BOOL ok = FALSE;
    if (FAILED(IWICImagingFactory_CreateStream(g_wic, &st))) return FALSE;
    if (FAILED(IWICStream_InitializeFromFilename(st, path, GENERIC_WRITE))) goto done;
    if (FAILED(IWICImagingFactory_CreateEncoder(g_wic, &GUID_ContainerFormatJpeg, NULL, &enc))) goto done;
    IWICBitmapEncoder_Initialize(enc, (IStream *)st, WICBitmapEncoderNoCache);
    if (FAILED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, &props))) goto done;
    PROPBAG2 opt = { 0 }; opt.pstrName = L"ImageQuality"; VARIANT v; VariantInit(&v); v.vt = VT_R4; v.fltVal = quality / 100.0f;
    IPropertyBag2_Write(props, 1, &opt, &v);
    IWICBitmapFrameEncode_Initialize(fr, props);
    IWICBitmapFrameEncode_SetSize(fr, w, h);
    WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR; IWICBitmapFrameEncode_SetPixelFormat(fr, &pf);
    BYTE *row = malloc((size_t)w * 3);
    for (int y = 0; y < h; y++) {
        const BYTE *s = bgra + (size_t)y * stride;
        for (int x = 0; x < w; x++) { row[x * 3] = s[x * 4]; row[x * 3 + 1] = s[x * 4 + 1]; row[x * 3 + 2] = s[x * 4 + 2]; }
        IWICBitmapFrameEncode_WritePixels(fr, 1, w * 3, w * 3, row);
    }
    free(row);
    ok = SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc));
done:
    if (props) IPropertyBag2_Release(props);
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (st) IWICStream_Release(st);
    return ok;
}

/* captures CS2's client area to path (JPEG) */
static BOOL Screenshot(const wchar_t *path)
{
    EnsureFront();
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!g_dup && !DupInit()) { Sleep(200); continue; }
        IDXGIResource *res = NULL; DXGI_OUTDUPL_FRAME_INFO fi;
        /* take a couple of frames so the image is current */
        HRESULT hr = S_OK;
        for (int k = 0; k < 3; k++) {
            hr = IDXGIOutputDuplication_AcquireNextFrame(g_dup, 300, &fi, &res);
            if (hr == DXGI_ERROR_WAIT_TIMEOUT && k > 0) break;
            if (FAILED(hr)) break;
            if (k < 2) { IDXGIResource_Release(res); res = NULL; IDXGIOutputDuplication_ReleaseFrame(g_dup); }
        }
        if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) { if (res) IDXGIResource_Release(res); DupInit(); continue; }
        if (!res) { Sleep(100); continue; }
        ID3D11Texture2D *tex = NULL; IDXGIResource_QueryInterface(res, &IID_ID3D11Texture2D, (void **)&tex);
        D3D11_TEXTURE2D_DESC td; ID3D11Texture2D_GetDesc(tex, &td);
        D3D11_TEXTURE2D_DESC sd = td; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0;
        ID3D11Texture2D *stg = NULL; BOOL ok = FALSE;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &sd, NULL, &stg))) {
            ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)stg, (ID3D11Resource *)tex);
            D3D11_MAPPED_SUBRESOURCE map;
            if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &map))) {
                RECT cr; GetClientRect(g_wnd, &cr); POINT tl = { 0, 0 }; ClientToScreen(g_wnd, &tl);
                int x0 = tl.x - g_outRect.left, y0 = tl.y - g_outRect.top, w = cr.right, h = cr.bottom;
                if (x0 < 0) { w += x0; x0 = 0; }
                if (y0 < 0) { h += y0; y0 = 0; }
                if (x0 + w > (int)td.Width) w = td.Width - x0;
                if (y0 + h > (int)td.Height) h = td.Height - y0;
                if (w > 0 && h > 0)
                    ok = SaveJpeg(path, (BYTE *)map.pData + (size_t)y0 * map.RowPitch + (size_t)x0 * 4, w, h, map.RowPitch, Opt(L"jpeg_quality", 90));
                ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
            }
            ID3D11Texture2D_Release(stg);
        }
        ID3D11Texture2D_Release(tex); IDXGIResource_Release(res); IDXGIOutputDuplication_ReleaseFrame(g_dup);
        if (ok) return TRUE;
    }
    Log(L"  screenshot failed (if this keeps happening, set CS2 to windowed or fullscreen windowed)");
    return FALSE;
}

/* ------------------------------------------------------------------ results */
static FILE *g_res; static wchar_t g_dir[MAX_PATH];
static void Metric(const char *name, double v, const char *unit)
{
    fprintf(g_res, "metric\t%s\t%.3f\t%s\n", name, v, unit); fflush(g_res);
    Log(L"  %hs = %.2f %hs", name, v, unit);
}
static void Shot(const char *name)
{
    wchar_t file[128], path[MAX_PATH]; _snwprintf(file, 128, L"%hs.jpg", name);
    _snwprintf(path, MAX_PATH, L"%ls\\%ls", g_dir, file);
    ExecOk("cl_drawhud 0"); Sleep(150);
    if (Screenshot(path)) { fprintf(g_res, "shot\t%s\t%ls\n", name, file); fflush(g_res); Log(L"  screenshot %ls", file); }
    ExecOk("cl_drawhud 1");
}

/* ------------------------------------------------------------------ tests */
static void TestTick(int runs)
{
    Log(L"Test 0: tick timing (cl_ticktiming print)");
    for (int r = 1; r <= runs; r++) {
        char *o = Exec("cl_ticktiming print", 5000);
        if (!o) { Log(L"  no reply"); continue; }
        char *p = strstr(o, "FirstInput -> NetSend");
        if (p) { p = strchr(p, ':'); double v; if (p && sscanf(p + 1, "%lf", &v) == 1) Metric("tick_firstinput_netsend", v, "ms"); }
        else Log(L"  FirstInput -> NetSend not found in the output (play a few seconds on the server first)");
        free(o); Sleep(1500);
    }
}

static BOOL GoSpot(const char *spot, const char *extra)
{
    char cmd[1024]; snprintf(cmd, sizeof cmd, "%s;%s", spot, extra ? extra : "");
    ExecOk(cmd); Sleep(700);                 /* land and settle */
    return TRUE;
}

/* samples getpos every intervalMs for durMs; returns positions */
static int Sample(Pos *out, int max, int durMs, int intervalMs, void (*during)(double t, void *), void *ctx)
{
    LogSync();
    char *buf = NULL; size_t len = 0;
    double t0 = NowMs(), next = t0;
    while (NowMs() - t0 < durMs) {
        double t = NowMs() - t0;
        if (during) during(t, ctx);
        if (NowMs() >= next) { Key(K_POS, TRUE); KeyRaw(K_POS, FALSE); next += intervalMs; }
        Sleep(1);
    }
    /* marker so we know every getpos has been logged */
    int m = ++g_mark; char mark[64]; snprintf(mark, sizeof mark, "TTMARK_%d_%lu", m, GetTickCount());
    wchar_t wp[MAX_PATH]; _snwprintf(wp, MAX_PATH, L"%ls\\tt_cmd.cfg", g_cfgdir);
    FILE *f = _wfopen(wp, L"wb"); if (f) { fprintf(f, "echo %s\n", mark); fclose(f); }
    Tap(K_EXEC, 25);
    double tw = NowMs();
    while (NowMs() - tw < 4000) { LogRead(&buf, &len); if (buf && strstr(buf, mark)) break; Sleep(15); }
    int n = buf ? ParsePositions(buf, out, max) : 0;
    free(buf); return n;
}

typedef struct { int crouch, ducked, released; } JumpCtx;
static void JumpDuring(double t, void *c)
{
    JumpCtx *j = c;
    if (j->crouch && !j->ducked && t >= 150) { Key(K_DUCK, TRUE); j->ducked = 1; }
    if (j->crouch && j->ducked == 1 && t >= 900) { KeyRaw(K_DUCK, FALSE); j->ducked = 2; }
}
static void TestJump(int runs)
{
    char spot[512];
    if (!Spot(L"jump", spot, sizeof spot)) { Log(L"Test 2: jump - skipped (no 'jump' spot; ticktest_runner savespot jump)"); return; }
    Log(L"Test 2: jump height (standing and crouch jump)");
    for (int crouch = 0; crouch <= 1; crouch++)
        for (int r = 1; r <= runs + 2; r++) {
            GoSpot(spot, "slot3");
            Pos p0[4]; int n0 = Sample(p0, 4, 40, 30, NULL, NULL);
            if (n0 < 1) { Log(L"  no getpos output - is ticktest_auto loaded?"); return; }
            Key(K_JUMP, TRUE); Sleep(30); KeyRaw(K_JUMP, FALSE);
            JumpCtx jc = { crouch, 0, 0 };
            Pos p[400]; int n = Sample(p, 400, 1100, 8, JumpDuring, &jc);
            if (jc.ducked == 1) KeyRaw(K_DUCK, FALSE);
            double top = p0[n0 - 1].z; for (int i = 0; i < n; i++) if (p[i].z > top) top = p[i].z;
            Metric(crouch ? "jump_crouch_eye_peak" : "jump_standing_height", top - p0[n0 - 1].z, "units");
            Sleep(500);
        }
}

typedef struct { int tapMs, phase; double tRelease; } StrafeCtx;
static void TestStrafe(int runs)
{
    char spot[512];
    if (!Spot(L"strafe", spot, sizeof spot)) { Log(L"Test 3: counter-strafe - skipped (no 'strafe' spot)"); return; }
    int tap = Opt(L"strafe_tap_ms", 80);
    Log(L"Test 3: counter-strafe (hold A 1 s, tap D %d ms)", tap);
    for (int r = 1; r <= runs + 2; r++) {
        GoSpot(spot, "slot3");
        Key(K_LEFT, TRUE); Sleep(900);
        Pos a[8]; int na = Sample(a, 8, 100, 50, NULL, NULL);           /* two samples while at full speed */
        /* release left and tap right in one go */
        Key2(K_LEFT, FALSE, K_RIGHT, TRUE); Sleep(tap); KeyRaw(K_RIGHT, FALSE);
        Pos p[200]; int n = Sample(p, 200, 700, 15, NULL, NULL);
        if (na < 2 || n < 3) { Log(L"  not enough getpos samples"); continue; }
        Pos s0 = a[na - 2], s1 = a[na - 1];
        double dx = s1.x - s0.x, dy = s1.y - s0.y, dl = sqrt(dx * dx + dy * dy);
        if (dl < 0.01) { Log(L"  did not move - check the strafe spot has room to the left"); continue; }
        double ux = dx / dl, uy = dy / dl;
        Pos f = p[n - 1];
        double slide = (f.x - s1.x) * ux + (f.y - s1.y) * uy;            /* + kept sliding left, - came back right */
        int still = n - 1; while (still > 0 && fabs(p[still].x - p[still - 1].x) < 0.01 && fabs(p[still].y - p[still - 1].y) < 0.01) still--;
        Metric("strafe_slide_after_stop", slide, "units");
        Metric("strafe_samples_until_still", (double)still, "samples (15 ms)");
        Sleep(400);
    }
}

static void TestSpray(int runs)
{
    char spot[512];
    if (!Spot(L"wall", spot, sizeof spot)) { Log(L"Test 5: spray - skipped (no 'wall' spot)"); return; }
    Log(L"Test 5: AK spray against the wall (impacts: client vs server)");
    for (int r = 1; r <= runs; r++) {
        GoSpot(spot, "give weapon_ak47;slot1"); Sleep(1500);
        Key(K_FIRE, TRUE); Sleep(3100); KeyRaw(K_FIRE, FALSE); Sleep(400);
        char name[64]; snprintf(name, sizeof name, "spray_run%d", r); Shot(name);
        Log(L"  waiting 11 s for the impacts to fade"); Sleep(11000);
    }
}

static void TestFirstShot(int runs)
{
    char spot[512];
    if (!Spot(L"wall", spot, sizeof spot)) { Log(L"Test 4: first shot - skipped (no 'wall' spot)"); return; }
    int tap = Opt(L"strafe_tap_ms", 80);
    Log(L"Test 4: first shot after a counter-strafe (10 shots per run)");
    for (int r = 1; r <= runs; r++) {
        for (int s = 0; s < 10; s++) {
            GoSpot(spot, s == 0 ? "give weapon_ak47;slot1" : "slot1"); if (s == 0) Sleep(1200);
            Key(K_LEFT, TRUE); Sleep(600);
            Key2(K_LEFT, FALSE, K_RIGHT, TRUE); Sleep(tap); KeyRaw(K_RIGHT, FALSE);
            Tap(K_FIRE, 30); Sleep(900);
        }
        char name[64]; snprintf(name, sizeof name, "firstshot_run%d", r); Shot(name);
        Log(L"  waiting 11 s for the impacts to fade"); Sleep(11000);
    }
}

static void TestGrenades(int runs)
{
    char sel[64]; OptStr(L"grenade_select", L"slot8", sel, sizeof sel);
    int clearWait = Opt(L"smoke_clear_wait", 3), any = 0;
    for (int g = 1; g <= 9; g++) {
        wchar_t k[32], kv[32], kt[32]; _snwprintf(k, 32, L"grenade%d", g); _snwprintf(kv, 32, L"grenade%d_view", g); _snwprintf(kt, 32, L"grenade%d_throw", g);
        char spot[512], view[512], how[32] = "normal"; BOOL hasView;
        if (!Spot(k, spot, sizeof spot)) continue;
        any = 1; hasView = Spot(kv, view, sizeof view); Spot(kt, how, sizeof how);
        BOOL jump = !_stricmp(how, "jump");
        Log(L"Test 1: grenade%d (%hs throw)", g, jump ? "jump" : "normal");
        for (int r = 1; r <= runs; r++) {
            char cmd[256]; snprintf(cmd, sizeof cmd, "give weapon_smokegrenade;%s", sel);
            GoSpot(spot, cmd); Sleep(1200);
            if (jump) { Key(K_FIRE, TRUE); Sleep(500); Key2(K_JUMP, TRUE, K_FIRE, FALSE); Sleep(60); KeyRaw(K_JUMP, FALSE); }
            else { Key(K_FIRE, TRUE); Sleep(500); KeyRaw(K_FIRE, FALSE); }
            Sleep(1800);
            char name[64]; snprintf(name, sizeof name, "grenade%d_throw_run%d", g, r); Shot(name);
            if (hasView) { ExecOk(view); Sleep(1800); snprintf(name, sizeof name, "grenade%d_land_run%d", g, r); Shot(name); }
            ExecOk("ent_fire smokegrenade_projectile kill"); Sleep(clearWait * 1000);
        }
    }
    if (!any) Log(L"Test 1: grenades - skipped (no grenade1 spot)");
}

/* ------------------------------------------------------------------ commands */
static void CmdSetup(void)
{
    Attach(FALSE);
    wchar_t wp[MAX_PATH];
    _snwprintf(wp, MAX_PATH, L"%ls\\ticktest_auto.cfg", g_cfgdir);
    FILE *f = _wfopen(wp, L"wb"); if (!f) Die(L"cannot write to CS2's cfg folder"); fputs(AUTO_CFG, f); fclose(f);
    _snwprintf(wp, MAX_PATH, L"%ls\\ticktest_auto_off.cfg", g_cfgdir);
    f = _wfopen(wp, L"wb"); if (f) { fputs(AUTO_OFF_CFG, f); fclose(f); }
    WriteDefaultIni();
    Log(L"Wrote ticktest_auto.cfg and ticktest_auto_off.cfg to %ls", g_cfgdir);
    Log(L"Next:");
    Log(L"  1. Add -condebug to CS2's launch options in Steam (CS2 > Properties > Launch options).");
    Log(L"  2. Start CS2 with the Client Launcher, join your test server, and on the server run  exec ticktest");
    Log(L"  3. In CS2's console run  exec ticktest_auto  (binds keypad keys; undo with  exec ticktest_auto_off)");
    Log(L"  4. Save spots:  ticktest_runner savespot jump | strafe | wall | grenade1 | grenade1_view ...");
    Log(L"  5. ticktest_runner run   (once at 64 tick, once at 128), then  ticktest_runner compare 64 128");
}

static void CmdSaveSpot(const wchar_t *name)
{
    Attach(TRUE); WriteDefaultIni();
    Log(L"Switch to CS2 and stand on the spot for '%ls', looking the way the test should look.", name);
    for (int i = 5; i > 0; i--) { Log(L"  saving in %d...", i); Sleep(1000); }
    char *o = Exec("getpos", 4000);
    if (!o) Die(L"no reply from CS2 (is ticktest_auto loaded and is CS2 in front?)");
    char *p = strstr(o, "setpos "), *q = p ? strstr(p, "setang ") : NULL;
    if (!p || !q) { free(o); Die(L"getpos printed no position"); }
    char *e = q; while (*e && *e != '\r' && *e != '\n') e++; *e = 0;
    for (char *c = p; *c; c++) if (*c == '\r' || *c == '\n') *c = ' ';
    wchar_t w[512]; MultiByteToWideChar(CP_UTF8, 0, p, -1, w, 512);
    WritePrivateProfileStringW(L"spots", name, w, g_ini);
    Log(L"Saved %ls = %ls", name, w);
    if (!wcsncmp(name, L"grenade", 7) && !wcsstr(name, L"_"))
        Log(L"Tip: add  %ls_throw=jump  under [spots] in ticktest_runner.ini for a jump-throw, and save %ls_view for the landing.", name, name);
    free(o);
}

static int PatchedRate(void)
{
    wchar_t la[MAX_PATH], st[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return 0;
    _snwprintf(st, MAX_PATH, L"%ls\\CS2-128-tick\\backup", la); tp_set_store(st);   /* same store as the launchers */
    int r = tp_status(g_root, NULL);
    return r;
}

static void CmdRun(const wchar_t *label, const wchar_t *tests)
{
    Attach(TRUE); WriteDefaultIni();
    int rate = PatchedRate();
    wchar_t lab[64];
    if (label && label[0]) wcsncpy(lab, label, 63), lab[63] = 0; else _snwprintf(lab, 64, L"%d", rate > 0 ? rate : 0);
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t res[MAX_PATH]; _snwprintf(res, MAX_PATH, L"%ls\\results", g_exedir); CreateDirectoryW(res, NULL);
    _snwprintf(g_dir, MAX_PATH, L"%ls\\%ls_%04d%02d%02d_%02d%02d%02d", res, lab, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    CreateDirectoryW(g_dir, NULL);
    wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls\\run.log", g_dir); g_log = _wfopen(p, L"w, ccs=UTF-8");
    _snwprintf(p, MAX_PATH, L"%ls\\results.txt", g_dir); g_res = _wfopen(p, L"wb");
    if (!g_res) Die(L"cannot write the results folder");
    fprintf(g_res, "label\t%ls\npatched_rate\t%d\nrunner\t%ls\n", lab, rate, RUNNER_VER);
    int runs = Opt(L"runs", 3); if (runs < 1) runs = 1; if (runs > 10) runs = 10;
    Log(L"ticktest_runner %ls - run '%ls' (client DLLs patched to %d tick), %d runs per test", RUNNER_VER, lab, rate, runs);
    Log(L"Results: %ls", g_dir);
    Log(L"Keep CS2 in front and don't touch mouse or keyboard. Press Pause to abort.");
    Log(L"Starting in 5 s - switch to CS2 now.");
    Sleep(5000);
    ExecOk("echo ticktest_runner connected");
    BOOL all = !tests || !tests[0];
#define WANT(n) (all || wcsstr(tests, n))
    if (WANT(L"tick")) TestTick(runs);
    if (WANT(L"jump")) TestJump(runs);
    if (WANT(L"strafe")) TestStrafe(runs);
    if (WANT(L"grenade")) TestGrenades(runs);
    if (WANT(L"firstshot")) TestFirstShot(runs);
    if (WANT(L"spray")) TestSpray(runs);
    ReleaseAll();
    fclose(g_res); g_res = NULL;
    Log(L"Done. Results in %ls", g_dir);
    Log(L"Compare two runs:  ticktest_runner compare 64 128");
}

/* ---------- compare */
typedef struct { char name[64]; double v[64]; int n; char unit[32]; } Series;
typedef struct { char name[64]; wchar_t file[128]; } ShotRef;
typedef struct { wchar_t dir[MAX_PATH], label[64]; Series s[64]; int ns; ShotRef sh[256]; int nsh; int rate; } RunData;

static BOOL LatestDir(const wchar_t *label, wchar_t *out)
{
    /* label may be a folder path or a label (latest results\<label>_*) */
    if (PathIsDirectoryW(label)) { wcscpy(out, label); return TRUE; }
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls\\results\\%ls_*", g_exedir, label);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) return FALSE;
    wchar_t best[MAX_PATH] = L"";
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, best) > 0) wcscpy(best, fd.cFileName); } while (FindNextFileW(h, &fd));
    FindClose(h); if (!best[0]) return FALSE;
    _snwprintf(out, MAX_PATH, L"%ls\\results\\%ls", g_exedir, best); return TRUE;
}
static BOOL LoadRun(const wchar_t *label, RunData *r)
{
    memset(r, 0, sizeof *r);
    if (!LatestDir(label, r->dir)) return FALSE;
    wcsncpy(r->label, label, 63);
    wchar_t p[MAX_PATH]; _snwprintf(p, MAX_PATH, L"%ls\\results.txt", r->dir);
    FILE *f = _wfopen(p, L"rb"); if (!f) return FALSE;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *a = strtok(line, "\t"), *b = strtok(NULL, "\t"), *c = strtok(NULL, "\t"), *d = strtok(NULL, "\t");
        if (!a || !b) continue;
        if (!strcmp(a, "patched_rate")) r->rate = atoi(b);
        else if (!strcmp(a, "label")) MultiByteToWideChar(CP_UTF8, 0, b, -1, r->label, 64);
        else if (!strcmp(a, "metric") && c) {
            Series *s = NULL; for (int i = 0; i < r->ns; i++) if (!strcmp(r->s[i].name, b)) s = &r->s[i];
            if (!s && r->ns < 64) { s = &r->s[r->ns++]; strncpy(s->name, b, 63); if (d) strncpy(s->unit, d, 31); }
            if (s && s->n < 64) s->v[s->n++] = atof(c);
        } else if (!strcmp(a, "shot") && c && r->nsh < 256) {
            strncpy(r->sh[r->nsh].name, b, 63); MultiByteToWideChar(CP_UTF8, 0, c, -1, r->sh[r->nsh].file, 128); r->nsh++;
        }
    }
    fclose(f); return TRUE;
}
static void Stats(const Series *s, double *mean, double *sd)
{
    double m = 0; for (int i = 0; i < s->n; i++) m += s->v[i]; m = s->n ? m / s->n : 0;
    double v = 0; for (int i = 0; i < s->n; i++) v += (s->v[i] - m) * (s->v[i] - m);
    *mean = m; *sd = s->n > 1 ? sqrt(v / (s->n - 1)) : 0;
}

/* decodes a JPEG to 32bpp BGRA */
static BYTE *LoadImage32(const wchar_t *path, UINT *w, UINT *h)
{
    IWICBitmapDecoder *dec = NULL; IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *cv = NULL; BYTE *px = NULL;
    if (FAILED(IWICImagingFactory_CreateDecoderFromFilename(g_wic, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return NULL;
    if (SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(g_wic, &cv)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) {
        IWICBitmapSource_GetSize((IWICBitmapSource *)cv, w, h);
        px = malloc((size_t)*w * *h * 4);
        if (px && FAILED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)cv, NULL, *w * 4, *w * *h * 4, px))) { free(px); px = NULL; }
    }
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    IWICBitmapDecoder_Release(dec);
    return px;
}
/* writes an amplified difference image; returns % of pixels that differ clearly, or -1 */
static double DiffImage(const wchar_t *a, const wchar_t *b, const wchar_t *out)
{
    UINT wa, ha, wb, hb; BYTE *pa = LoadImage32(a, &wa, &ha), *pb = LoadImage32(b, &wb, &hb);
    double pct = -1;
    if (pa && pb && wa == wb && ha == hb) {
        size_t n = (size_t)wa * ha, changed = 0;
        BYTE *d = malloc(n * 4);
        for (size_t i = 0; i < n; i++) {
            int dr = abs(pa[i * 4 + 2] - pb[i * 4 + 2]), dg = abs(pa[i * 4 + 1] - pb[i * 4 + 1]), db = abs(pa[i * 4] - pb[i * 4]);
            int m = dr > dg ? dr : dg; if (db > m) m = db;
            if (m > 32) changed++;
            int g = (pa[i * 4] + pa[i * 4 + 1] + pa[i * 4 + 2]) / 12;      /* dim greyscale of A as background */
            int hot = m * 4 > 255 ? 255 : m * 4;
            d[i * 4] = (BYTE)g; d[i * 4 + 1] = (BYTE)(g + hot / 3 > 255 ? 255 : g + hot / 3); d[i * 4 + 2] = (BYTE)(g + hot > 255 ? 255 : g + hot); d[i * 4 + 3] = 255;
        }
        SaveJpeg(out, d, wa, ha, wa * 4, 85);
        free(d); pct = 100.0 * changed / n;
    }
    free(pa); free(pb); return pct;
}
static void HtmlEsc(FILE *f, const char *s) { for (; *s; s++) { if (*s == '<') fputs("&lt;", f); else if (*s == '&') fputs("&amp;", f); else fputc(*s, f); } }

static const char *MetricInfo(const char *m)
{
    if (!strcmp(m, "tick_firstinput_netsend")) return "cl_ticktiming FirstInput -&gt; NetSend: ~14-15 ms at 64, ~6-7 ms at 128. Confirms the rate of the run.";
    if (!strcmp(m, "jump_standing_height")) return "Highest point of a standing jump above the start (getpos eye position).";
    if (!strcmp(m, "jump_crouch_eye_peak")) return "Highest eye position of a crouch jump above the standing start (getpos gives the eye; crouching lowers it, so compare runs, not absolute height).";
    if (!strcmp(m, "strafe_slide_after_stop")) return "Distance moved after the counter-strafe (+ = kept sliding, - = came back). Closer to 0 = cleaner stop.";
    if (!strcmp(m, "strafe_samples_until_still")) return "getpos samples (15 ms apart) until the player stopped moving. Fewer = faster stop.";
    return "";
}

static void CmdCompare(const wchar_t *A, const wchar_t *B)
{
    static RunData ra, rb;
    if (!LoadRun(A, &ra)) Die(L"no results for the first run (label or folder)");
    if (!LoadRun(B, &rb)) Die(L"no results for the second run (label or folder)");
    wchar_t out[MAX_PATH], dd[MAX_PATH];
    _snwprintf(out, MAX_PATH, L"%ls\\results\\report_%ls_vs_%ls.html", g_exedir, ra.label, rb.label);
    _snwprintf(dd, MAX_PATH, L"%ls\\results\\diff_%ls_vs_%ls", g_exedir, ra.label, rb.label); CreateDirectoryW(dd, NULL);
    FILE *f = _wfopen(out, L"wb"); if (!f) Die(L"cannot write the report");
    fprintf(f, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>CS2 tick test: %ls vs %ls</title><style>"
               "body{font-family:system-ui,Segoe UI,Arial,sans-serif;margin:24px;background:#111;color:#ddd}"
               "h1{font-size:22px}h2{font-size:17px;margin-top:28px;border-bottom:1px solid #333;padding-bottom:4px}"
               "table{border-collapse:collapse;margin:8px 0}td,th{border:1px solid #333;padding:5px 9px;text-align:right}"
               "th{background:#1d1d1d}td.l,th.l{text-align:left}.same{color:#8a8}.diff{color:#fc6;font-weight:600}.note{color:#999;font-size:13px}"
               ".row{display:flex;gap:10px;flex-wrap:wrap}.row figure{margin:0;flex:1;min-width:300px}.row img{width:100%%;border:1px solid #333}"
               "figcaption{font-size:13px;color:#aaa;margin:3px 0 10px}</style></head><body>", ra.label, rb.label);
    fprintf(f, "<h1>CS2 tick test: %ls vs %ls</h1><p class=note>Runs: %ls (client DLLs at %d tick) and %ls (at %d tick). "
               "Mean &plusmn; standard deviation over the runs. <b>Consistent difference</b> = the means differ by more than twice their combined uncertainty.</p>",
            ra.label, rb.label, ra.dir, ra.rate, rb.dir, rb.rate);
    fprintf(f, "<h2>Measurements</h2><table><tr><th class=l>measurement</th><th>%ls</th><th>%ls</th><th>difference</th><th class=l>verdict</th><th class=l>what it is</th></tr>", ra.label, rb.label);
    for (int i = 0; i < ra.ns; i++) {
        Series *sa = &ra.s[i], *sb = NULL;
        for (int j = 0; j < rb.ns; j++) if (!strcmp(rb.s[j].name, sa->name)) sb = &rb.s[j];
        if (!sb) continue;
        double ma, sda, mb, sdb; Stats(sa, &ma, &sda); Stats(sb, &mb, &sdb);
        double se = sqrt((sa->n ? sda * sda / sa->n : 0) + (sb->n ? sdb * sdb / sb->n : 0));
        BOOL diff = fabs(mb - ma) > 2 * se && fabs(mb - ma) > 0.05;
        fprintf(f, "<tr><td class=l>"); HtmlEsc(f, sa->name);
        fprintf(f, "</td><td>%.2f &plusmn; %.2f %s (n=%d)</td><td>%.2f &plusmn; %.2f %s (n=%d)</td><td>%+.2f</td><td class=\"l %s\">%s</td><td class=\"l note\">%s</td></tr>",
                ma, sda, sa->unit, sa->n, mb, sdb, sb->unit, sb->n, mb - ma, diff ? "diff" : "same", diff ? "consistent difference" : "no clear difference", MetricInfo(sa->name));
    }
    fprintf(f, "</table>");
    fprintf(f, "<h2>Screenshots</h2><p class=note>Left: %ls, middle: %ls, right: where they differ (bright = different). "
               "Smoke and effects animate, so some difference is always there; look for things that moved: the smoke's position, the impact pattern, client vs server impacts.</p>", ra.label, rb.label);
    for (int i = 0; i < ra.nsh; i++) {
        ShotRef *a = &ra.sh[i], *b = NULL;
        for (int j = 0; j < rb.nsh; j++) if (!strcmp(rb.sh[j].name, a->name)) b = &rb.sh[j];
        if (!b) continue;
        wchar_t pa[MAX_PATH], pb[MAX_PATH], pd[MAX_PATH], rel[MAX_PATH];
        _snwprintf(pa, MAX_PATH, L"%ls\\%ls", ra.dir, a->file); _snwprintf(pb, MAX_PATH, L"%ls\\%ls", rb.dir, b->file);
        _snwprintf(pd, MAX_PATH, L"%ls\\%hs_diff.jpg", dd, a->name);
        double pct = DiffImage(pa, pb, pd);
        fprintf(f, "<h3>"); HtmlEsc(f, a->name); fprintf(f, "</h3><div class=row>");
        wcscpy(rel, PathFindFileNameW(ra.dir));
        fprintf(f, "<figure><img src=\"%ls/%ls\"><figcaption>%ls</figcaption></figure>", rel, a->file, ra.label);
        wcscpy(rel, PathFindFileNameW(rb.dir));
        fprintf(f, "<figure><img src=\"%ls/%ls\"><figcaption>%ls</figcaption></figure>", rel, b->file, rb.label);
        if (pct >= 0) fprintf(f, "<figure><img src=\"%ls/%s_diff.jpg\"><figcaption>difference: %.1f%% of pixels clearly changed</figcaption></figure>", PathFindFileNameW(dd), a->name, pct);
        fprintf(f, "</div>");
    }
    fprintf(f, "<p class=note>Made by ticktest_runner %ls. LAN / -insecure test server only.</p></body></html>", RUNNER_VER);
    fclose(f);
    Log(L"Report: %ls", out);
    ShellExecuteW(NULL, L"open", out, NULL, NULL, SW_SHOWNORMAL);
}

static void Usage(void)
{
    wprintf(L"ticktest_runner %ls - CS2 128-Tick test kit, automatic runs with screenshots (LAN / -insecure only)\n\n"
            L"  ticktest_runner setup                  write ticktest_auto.cfg into CS2's cfg folder (once)\n"
            L"  ticktest_runner savespot <name>        save where you stand in CS2 (5 s countdown)\n"
            L"                                         names: jump  strafe  wall  grenade1..9  grenade1_view..\n"
            L"  ticktest_runner run [label] [tests]    run the tests; label defaults to the patched rate\n"
            L"                                         tests (comma list, default all): tick,jump,strafe,grenade,firstshot,spray\n"
            L"  ticktest_runner compare <A> <B>        HTML report comparing two runs (labels or result folders)\n\n"
            L"Needs: CS2 started with -insecure (Client Launcher) and -condebug (Steam launch options), the server\n"
            L"after  exec ticktest, and  exec ticktest_auto  in CS2's console. Press Pause to abort a run.\n", RUNNER_VER);
}

int wmain(int argc, wchar_t **argv)
{
    SetConsoleOutputCP(CP_UTF8);
    GetModuleFileNameW(NULL, g_exedir, MAX_PATH); PathRemoveFileSpecW(g_exedir);
    _snwprintf(g_ini, MAX_PATH, L"%ls\\ticktest_runner.ini", g_exedir);
    SetProcessDPIAware();
    timeBeginPeriod(1);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&g_wic))) Die(L"WIC is not available");
    if (argc < 2) { Usage(); return 0; }
    if (!_wcsicmp(argv[1], L"setup")) CmdSetup();
    else if (!_wcsicmp(argv[1], L"savespot") && argc >= 3) CmdSaveSpot(argv[2]);
    else if (!_wcsicmp(argv[1], L"run")) {
        const wchar_t *label = NULL, *tests = NULL;
        for (int i = 2; i < argc; i++) {
            if (wcschr(argv[i], L',') || wcsstr(L"tick jump strafe grenade firstshot spray", argv[i])) tests = argv[i]; else label = argv[i];
        }
        CmdRun(label, tests);
    } else if (!_wcsicmp(argv[1], L"compare") && argc >= 4) { Attach(FALSE); CmdCompare(argv[2], argv[3]); }
    else Usage();
    ReleaseAll();
    return 0;
}
