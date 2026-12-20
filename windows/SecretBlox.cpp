// SecretBlox
// Real per-pixel motion blur for Roblox, plus a Roblox optimizer that works with Froststrap, Bloxstrap, Fishstrap
// and the plain Roblox player. Nothing is injected into Roblox and no game file is changed.
//
// Motion blur, every time the game shows a new frame:
//   1. the screen is read with the Windows Desktop Duplication API (what screen recorders use);
//   2. the motion of every part of the picture since the previous frame is estimated on the GPU (block matching on a
//      pyramid of small grey-scale copies, coarse to fine, with sub-pixel precision, cleaned and steadied over time);
//   3. each moving pixel is blurred along its own motion vector, and only moving pixels are drawn: everything still
//      (the HUD, the chat, the player) stays the live, sharp game picture;
//   4. the result is shown in a click-through window above the game, which screen capture ignores.
//
// Optimizer: picks a profile from the graphics card and memory (or the one chosen in the window) and writes
//   - Roblox's allowlisted FastFlags, into the FastFlag file of each bootstrapper found (Froststrap, Bloxstrap,
//     Fishstrap, Voidstrap) and into the plain Roblox player's ClientSettings, keeping every flag already there;
//   - the graphics quality and the frame rate limit, into Roblox's GlobalBasicSettings_13.xml while Roblox is closed;
//   - "high performance GPU" for Roblox in Windows' graphics settings (laptops with two GPUs).
// Every file is backed up first (*.secretblox.bak) and "Ripristina originali" / "SecretBlox.exe /restore" puts the
// original values back.
//
// Build (MinGW-w64): see build.sh

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dxgi1_5.h>
#include <dcomp.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include <wchar.h>
#include <tlhelp32.h>
#include <commctrl.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <string>
#include <vector>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x11
#endif

template <class T> static void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }

// ---------------------------------------------------------------- settings and log

static WCHAR g_dir[MAX_PATH];        // the program's folder, with a trailing backslash
static WCHAR g_iniPath[MAX_PATH];
static int g_amountPct = 200;        // blur length, in % of the motion of one frame
static int g_maxBlurPx = 120;        // longest streak
static WCHAR g_targets[1024] = L"RobloxPlayerBeta.exe";   // ; separated
static bool g_enabled = true;
static bool g_autostart = true;      // start with Windows (HKCU Run)
static bool g_debugCapture = false;  // testing: screenshots see the blur window (it then also sees itself)
static bool g_debugDump = false;     // testing: save a few pictures of the blur while the camera moves
static int g_profile = 0;            // optimizer: 0 automatic, 1 max quality, 2 balanced, 3 performance, 4 leave Roblox alone
static bool g_gbsPending = false;    // quality and frame rate still to be written into Roblox's settings (when it closes)
static bool g_firstRun = false;      // no settings file yet
static int g_language = 0;           // 0 like Windows, 1 Italian, 2 English
static bool g_it = false;            // Italian texts (else English)
#define TR(it, en) (g_it ? (it) : (en))

// What the motion blur is doing, for the settings window
enum BlurState { BS_WAITING, BS_ACTIVE, BS_OFF, BS_NO_EXCLUDE, BS_FAILED };
static BlurState g_blurState = BS_WAITING;
static WCHAR g_failText[160];       // why the last set-up failed
static WCHAR g_gameName[64];        // the Roblox found in front

static void PickLanguage() {
    g_it = g_language == 1 || (g_language == 0 && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN);
}

static void Log(const char* fmt, ...) {
    static WCHAR path[MAX_PATH];
    if (!path[0]) {
        swprintf_s(path, L"%sSecretBlox.log", g_dir);
        HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);   // new each start
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    }
    static int lines;
    if (++lines > 3000) return;
    char buf[640];
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(buf + n, sizeof(buf) - n - 3, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
    buf[n++] = '\r';
    buf[n++] = '\n';
    HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD w;
    WriteFile(f, buf, n, &w, nullptr);
    CloseHandle(f);
}

static int IniInt(const WCHAR* key, int def) {   // also writes the default when the key is missing
    if ((int)GetPrivateProfileIntW(L"blur", key, INT_MIN, g_iniPath) == INT_MIN) {
        WCHAR v[16];
        swprintf_s(v, L"%d", def);
        WritePrivateProfileStringW(L"blur", key, v, g_iniPath);
    }
    return GetPrivateProfileIntW(L"blur", key, def, g_iniPath);
}

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static double Clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

// More optimization options (the "More options" window). 0 = automatic: the profile decides. Only FastFlags on
// Roblox's allowlist, plus Roblox's own frame rate limit and Windows' choice of graphics card.
struct Advanced {
    int renderer = 0;   // 1 DirectX 11, 2 Vulkan, 3 OpenGL
    int detail = 0;     // graphics detail (Roblox's 1-21 levels): 1 low, 2 medium, 3 high, 4 highest
    int textures = 0;   // 1 low ... 4 highest
    int msaa = 0;       // anti-aliasing: 1 off, 2 2x, 3 4x
    int grass = 0;      // 1 as the game has it, 2 still, 3 none
    int lod = 0;        // how far away things keep their detail: 1 near, 2 medium, 3 far
    int fps = 0;        // frame rate limit: 1 60, 2 120, 3 144, 4 240
    int voxel = 0;      // 1: simpler lighting (voxel lighting paused)
    int sky = 0;        // 1: plain grey sky
    int dpi = 0;        // 1: sharp interface on zoomed screens (no DPI scaling)
    int gpu = 0;        // 1: Windows runs Roblox on the strongest graphics card (laptops with two)
};
static Advanced g_adv;
static bool g_updCheck = true;   // look for new versions
static bool g_updForce = false;  // test: treat the published version as new even when it is the same (update_force=1)

static bool AdvAny() {
    const Advanced& a = g_adv;
    return a.renderer || a.detail || a.textures || a.msaa || a.grass || a.lod || a.voxel || a.sky || a.dpi;
}

static void LoadSettings() {
    swprintf_s(g_iniPath, L"%sSecretBlox.ini", g_dir);
    // first start: no profile chosen yet (the installer may already have written the start-with-Windows choice)
    g_firstRun = (int)GetPrivateProfileIntW(L"blur", L"profile", -1, g_iniPath) == -1;
    // settings of the first version, which worked differently
    g_amountPct = Clamp(IniInt(L"blur_amount", 200), 25, 800);
    g_maxBlurPx = Clamp(IniInt(L"max_blur_px", 120), 8, 400);
    g_enabled = IniInt(L"enabled", 1) != 0;
    g_autostart = IniInt(L"autostart", 1) != 0;
    g_profile = Clamp(IniInt(L"profile", 0), 0, 4);
    g_gbsPending = IniInt(L"gbs_pending", 0) != 0;
    g_language = Clamp(IniInt(L"language", 0), 0, 2);
    PickLanguage();
    g_updCheck = IniInt(L"update_check", 1) != 0;
    g_updForce = GetPrivateProfileIntW(L"blur", L"update_force", 0, g_iniPath) != 0;
    g_adv.renderer = Clamp(IniInt(L"adv_renderer", 0), 0, 3);
    g_adv.detail = Clamp(IniInt(L"adv_detail", 0), 0, 4);
    g_adv.textures = Clamp(IniInt(L"adv_textures", 0), 0, 4);
    g_adv.msaa = Clamp(IniInt(L"adv_msaa", 0), 0, 3);
    g_adv.grass = Clamp(IniInt(L"adv_grass", 0), 0, 3);
    g_adv.lod = Clamp(IniInt(L"adv_lod", 0), 0, 3);
    g_adv.fps = Clamp(IniInt(L"adv_fps", 0), 0, 4);
    g_adv.voxel = IniInt(L"adv_voxel", 0) != 0;
    g_adv.sky = IniInt(L"adv_sky", 0) != 0;
    g_adv.dpi = IniInt(L"adv_dpi", 0) != 0;
    g_adv.gpu = IniInt(L"adv_gpu", 0) != 0;
    g_debugCapture = GetPrivateProfileIntW(L"blur", L"debug_capture", 0, g_iniPath) != 0;
    g_debugDump = GetPrivateProfileIntW(L"blur", L"debug_dump", 0, g_iniPath) != 0;
    WCHAR probe[8];
    if (!GetPrivateProfileStringW(L"blur", L"games", L"", probe, 8, g_iniPath))
        WritePrivateProfileStringW(L"blur", L"games", L"RobloxPlayerBeta.exe", g_iniPath);
    GetPrivateProfileStringW(L"blur", L"games", L"RobloxPlayerBeta.exe", g_targets, ARRAYSIZE(g_targets), g_iniPath);
}

static void SaveEnabled() { WritePrivateProfileStringW(L"blur", L"enabled", g_enabled ? L"1" : L"0", g_iniPath); }

static void SaveInt(const WCHAR* key, int v) {
    WCHAR b[16];
    swprintf_s(b, L"%d", v);
    WritePrivateProfileStringW(L"blur", key, b, g_iniPath);
}

static void SaveAdvanced() {
    const Advanced& a = g_adv;
    const WCHAR* keys[] = {L"adv_renderer", L"adv_detail", L"adv_textures", L"adv_msaa", L"adv_grass", L"adv_lod",
                           L"adv_fps",      L"adv_voxel",  L"adv_sky",      L"adv_dpi",  L"adv_gpu"};
    int vals[] = {a.renderer, a.detail, a.textures, a.msaa, a.grass, a.lod, a.fps, a.voxel, a.sky, a.dpi, a.gpu};
    for (int i = 0; i < 11; i++) SaveInt(keys[i], vals[i]);
}

// Start with Windows: a value under HKCU\...\Run pointing at this program.
static void ApplyAutostart() {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k))
        return;
    if (g_autostart) {
        WCHAR exe[MAX_PATH], cmd[MAX_PATH + 2];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        swprintf_s(cmd, L"\"%s\"", exe);
        RegSetValueExW(k, L"SecretBlox", 0, REG_SZ, (const BYTE*)cmd, (DWORD)(wcslen(cmd) + 1) * sizeof(WCHAR));
    } else {
        RegDeleteValueW(k, L"SecretBlox");
    }
    RegCloseKey(k);
    WritePrivateProfileStringW(L"blur", L"autostart", g_autostart ? L"1" : L"0", g_iniPath);
}

// ---------------------------------------------------------------- the game in front

// Windows' graphics settings: Roblox on the high-performance GPU (matters on laptops with two; applies from the next
// start of that Roblox version). An existing choice of the user is left alone.
static void SetGpuPreference(const WCHAR* exe) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &k, nullptr))
        return;
    if (RegQueryValueExW(k, exe, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        const WCHAR v[] = L"GpuPreference=2;";
        RegSetValueExW(k, exe, 0, REG_SZ, (const BYTE*)v, sizeof(v));
        Log("GPU preference set for %ls", exe);
    }
    RegCloseKey(k);
}

static bool IsTargetProcess(DWORD pid) {
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return false;
    WCHAR path[MAX_PATH];
    DWORD len = MAX_PATH;
    bool ok = QueryFullProcessImageNameW(p, 0, path, &len);
    CloseHandle(p);
    if (!ok) return false;
    const WCHAR* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    if (!_wcsicmp(name, L"RobloxPlayerBeta.exe")) {   // Roblox, also through Froststrap, Bloxstrap, Fishstrap...
        SetGpuPreference(path);
        wcscpy_s(g_gameName, L"Roblox");
        return true;
    }
    // Roblox from the Microsoft Store: "Windows10Universal.exe" inside the ROBLOXCORPORATION package folder
    if (!_wcsicmp(name, L"Windows10Universal.exe")) {
        WCHAR up[MAX_PATH];
        wcscpy_s(up, path);
        _wcsupr_s(up);
        if (wcsstr(up, L"ROBLOX")) { wcscpy_s(g_gameName, L"Roblox (Microsoft Store)"); return true; }
    }
    WCHAR list[1024];
    wcscpy_s(list, g_targets);
    WCHAR* ctx = nullptr;
    for (WCHAR* t = wcstok_s(list, L";,", &ctx); t; t = wcstok_s(nullptr, L";,", &ctx)) {
        while (*t == L' ') t++;
        WCHAR* end = t + wcslen(t);
        while (end > t && end[-1] == L' ') *--end = 0;
        if (*t && !_wcsicmp(t, name)) { wcsncpy_s(g_gameName, name, _TRUNCATE); return true; }
    }
    return false;
}

static BOOL CALLBACK FindCoreWindow(HWND h, LPARAM lp) {
    WCHAR cls[64];
    if (GetClassNameW(h, cls, 64) && !wcscmp(cls, L"Windows.UI.Core.CoreWindow")) { *(HWND*)lp = h; return FALSE; }
    return TRUE;
}

// The monitor of the target game, if one is the active window. Microsoft Store apps (like Roblox from the Store) show
// in a frame window of ApplicationFrameHost.exe: the game's own window is a child of it.
static HMONITOR GameMonitor() {
    HWND fg = GetForegroundWindow();
    if (!fg || IsIconic(fg)) return nullptr;
    HWND app = fg;
    WCHAR cls[64] = L"";
    GetClassNameW(fg, cls, 64);
    if (!wcscmp(cls, L"ApplicationFrameWindow")) {
        HWND core = nullptr;
        EnumChildWindows(fg, FindCoreWindow, (LPARAM)&core);
        if (core) app = core;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(app, &pid);
    static DWORD lastPid;
    static bool lastResult;
    if (pid != lastPid) {
        lastPid = pid;
        lastResult = IsTargetProcess(pid);
        if (lastResult) Log("game in front: %ls (pid %lu)", g_gameName, (unsigned long)pid);
    }
    return lastResult ? MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) : nullptr;
}

// ---------------------------------------------------------------- shaders

static const char kShaders[] = R"(
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
Texture2D t3 : register(t3);   // the previous frame's final motion (1/4 size)
SamplerState sLin : register(s0);
cbuffer C : register(b0) {
    float2 srcSize;   // size of the pass's input picture(s)
    float2 dstSize;   // size of what the pass draws
    float amount;     // blur length / motion of one frame
    float maxLen;     // longest streak, px
    float lambda;     // block matching: cost of a vector away from the predicted one
    float seed;       // changes every frame (noise for the blur samples)
    float level;      // size factor of this level against the 1/4-size motion field (1, 2, 4, 8)
    float fade;       // 1, or less while the blur cannot keep up with the game (a late blur would not match it)
    float maxN;       // most samples along a trail (fewer on a PC that struggles)
    float pad;
};

float4 VS(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

static const float3 kLuma = float3(0.299, 0.587, 0.114);

// full-size colour -> grey at 1/4 size: each texel averages a 4x4 block (four bilinear samples of 2x2)
float LumaFromColor(float4 pos : SV_Position) : SV_Target {
    float2 base = (pos.xy - 0.5) * 4.0;
    float2 inv = 1.0 / srcSize;
    float s = dot(t0.SampleLevel(sLin, (base + float2(1, 1)) * inv, 0).rgb, kLuma);
    s += dot(t0.SampleLevel(sLin, (base + float2(3, 1)) * inv, 0).rgb, kLuma);
    s += dot(t0.SampleLevel(sLin, (base + float2(1, 3)) * inv, 0).rgb, kLuma);
    s += dot(t0.SampleLevel(sLin, (base + float2(3, 3)) * inv, 0).rgb, kLuma);
    return s * 0.25;
}

float LoadL(Texture2D t, int2 p) {
    return t.Load(int3(clamp(p, int2(0, 0), int2(srcSize) - 1), 0)).r;
}

// grey -> grey at half size with a 4x4 binomial filter (1 3 3 1): a plain 2x2 average lets fine repeating detail
// (fence bars, bricks) fold into a coarser moire that moves at the wrong speed, and the coarse levels then follow it
float LumaDown(float4 pos : SV_Position) : SV_Target {
    static const float k[4] = {1.0, 3.0, 3.0, 1.0};
    int2 q = int2(pos.xy) * 2 - 1;
    float s = 0;
    [unroll] for (int y = 0; y < 4; y++)
        [unroll] for (int x = 0; x < 4; x++) s += k[x] * k[y] * LoadL(t0, q + int2(x, y));
    return s / 64.0;
}

// The picture the camera's overall motion is measured on: 1/8 size, filtered properly (Gaussian, sigma 2 texels of
// the 1/4 level, t0) so that fine repeating detail is smoothed away instead of folding into a moire.
float LumaSoft(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float s = 0, wsum = 0;
    [unroll] for (int y = -4; y <= 5; y++)
        [unroll] for (int x = -4; x <= 5; x++) {
            float2 o = float2(x, y) - 0.5;
            float w = exp(-dot(o, o) / 8.0);
            s += w * LoadL(t0, p * 2 + int2(x, y));
            wsum += w;
        }
    return s / wsum;
}

// The camera's motion, measured in 4 x 3 zones of the picture (Roblox's camera turns around the character, so the
// motion differs from one part of the screen to another). Step 1: for each zone and each candidate shift (dx, dy) in
// -12..12 (at 1/8 size, so up to 96 px a frame), the mean difference over the zone (t0 this frame, t1 the previous
// one, both from LumaSoft). Big things (posts, signs, edges, the arrangement of flowers) decide it, so fine repetitive
// textures that fool small blocks follow the camera. 25 x 25 shifts per zone, zones side by side (100 x 75).
#define GRID_X 4
#define GRID_Y 3
float Global(float4 pos : SV_Position) : SV_Target {
    int2 ip = int2(pos.xy);
    int2 zone = ip / 25;
    int2 d = ip - zone * 25 - 12;
    int2 sz = int2(srcSize);
    int2 z0 = zone * sz / int2(GRID_X, GRID_Y), z1 = (zone + 1) * sz / int2(GRID_X, GRID_Y);
    // big screens: every 2nd/3rd... pixel (the picture is smooth here), about 3000 per shift at most
    int st = max(1, (int)ceil(sqrt((z1.x - z0.x) * (z1.y - z0.y) / 3000.0)));
    float s = 0, n = 0;
    [loop] for (int y = max(z0.y, d.y); y < min(z1.y, sz.y + d.y); y += st)
        [loop] for (int x = max(z0.x, d.x); x < min(z1.x, sz.x + d.x); x += st) {
            s += abs(t0.Load(int3(x, y, 0)).r - t1.Load(int3(int2(x, y) - d, 0)).r);
            n += 1;
        }
    return n > 0 ? s / n : 0;
}

// 1 if this frame's picture differs at all from the previous one's (t0, t1: 1/32-size grey), else 0. Repeats happen
// when the screen is redrawn without a new game frame (the game runs slower than the monitor): they are skipped.
float FrameDiff(float4 pos : SV_Position) : SV_Target {
    int2 sz = int2(srcSize);
    [loop] for (int y = 0; y < sz.y; y++)
        [loop] for (int x = 0; x < sz.x; x++)
            if (t0.Load(int3(x, y, 0)).r != t1.Load(int3(x, y, 0)).r) return 1;
    return 0;
}

// Step 2, one pixel per zone: the best of its 25 x 25 shifts (t0), sub-pixel, and how sure it is (z: 0 = unclear).
// t1 = the zones' result of the previous frame: when several shifts match equally well, the one closest to it wins.
static int2 gZone;
float G(int2 i) { return t0.Load(int3(gZone * 25 + i, 0)).r; }
float4 GlobalPick(float4 pos : SV_Position) : SV_Target {
    gZone = int2(pos.xy);
    float b = 1e9;
    int2 bi = int2(12, 12);
    [loop] for (int y = 0; y < 25; y++)
        [loop] for (int x = 0; x < 25; x++)
            if (G(int2(x, y)) < b) { b = G(int2(x, y)); bi = int2(x, y); }
    float mx = 0, my = 0;   // the typical difference along each axis through the best shift
    [loop] for (int k = 0; k < 25; k++) { mx += G(int2(k, bi.y)); my += G(int2(bi.x, k)); }
    mx /= 25.0;
    my /= 25.0;
    float tol = 0.05 * max(min(mx, my) - b, 0.0);
    float4 prev = t1.Load(int3(gZone, 0));
    float2 ref = prev.z > 0.3 ? prev.xy : float2(0, 0);
    float bestD = 1e9;
    int2 pick = bi;
    [loop] for (int y2 = 0; y2 < 25; y2++)
        [loop] for (int x2 = 0; x2 < 25; x2++) {
            float sv = G(int2(x2, y2));
            if (sv > b + tol) continue;
            float dd = length(float2(x2 - 12, y2 - 12) - ref) + sv / max(b + tol, 1e-6) * 1e-3;
            if (dd < bestD) { bestD = dd; pick = int2(x2, y2); }
        }
    bi = pick;
    float b0 = G(bi);
    float2 sub = float2(0, 0);   // V fit: a mean absolute difference grows linearly away from the true shift
    if (bi.x > 0 && bi.x < 24) {
        float l = G(bi - int2(1, 0)), r = G(bi + int2(1, 0)), dn = 2.0 * (max(l, r) - b0);
        if (dn > 1e-6) sub.x = clamp((l - r) / dn, -0.5, 0.5);
    }
    if (bi.y > 0 && bi.y < 24) {
        float u = G(bi - int2(0, 1)), w = G(bi + int2(0, 1)), dn = 2.0 * (max(u, w) - b0);
        if (dn > 1e-6) sub.y = clamp((u - w) / dn, -0.5, 0.5);
    }
    // distinct from the other shifts along each axis on its own: 0 when either direction is unclear
    float cx = mx > 1e-5 ? (mx - b0) / mx : 0.0, cy = my > 1e-5 ? (my - b0) / my : 0.0;
    float conf = saturate(min(cx, cy) * 2.5);
    return float4(float2(bi - 12) + sub, conf, 0);
}

// Step 3: the zones' motions (t0) made into one smooth motion: a fit of shift + rotation + zoom + tilt through them
// (what a turning, moving camera does), robust to zones that got it wrong (weights shrink with the distance from the
// fit). A zone that agrees with the fit keeps its own motion (near and far things move differently); one that does
// not, or is unsure, takes the fit's. One pixel per zone (each works the small fit out itself).
float Det3(float3 a, float3 b, float3 c) { return dot(a, cross(b, c)); }
float4 GlobalFit(float4 pos : SV_Position) : SV_Target {
    int2 me = int2(pos.xy);
    float2 v[GRID_X * GRID_Y], q[GRID_X * GRID_Y];
    float c[GRID_X * GRID_Y], w[GRID_X * GRID_Y];
    float csum = 0;
    [unroll] for (int k = 0; k < GRID_X * GRID_Y; k++) {
        int2 z = int2(k % GRID_X, k / GRID_X);
        float4 t = t0.Load(int3(z, 0));
        v[k] = t.xy;
        c[k] = t.z;
        w[k] = t.z;
        q[k] = (float2(z) + 0.5) / float2(GRID_X, GRID_Y) - 0.5;
        csum += t.z;
    }
    float3 ax = float3(0, 0, 0), ay = float3(0, 0, 0);   // motion = a.x + a.y * qx + a.z * qy
    bool fit = csum >= 2.0;
    [loop] for (int it = 0; it < 4 && fit; it++) {
        float3 m0 = 0, m1 = 0, m2 = 0, bx = 0, by = 0;   // the normal equations (columns of a symmetric matrix)
        [unroll] for (int k2 = 0; k2 < GRID_X * GRID_Y; k2++) {
            float3 f = float3(1.0, q[k2]);
            m0 += w[k2] * f.x * f;
            m1 += w[k2] * f.y * f;
            m2 += w[k2] * f.z * f;
            bx += w[k2] * v[k2].x * f;
            by += w[k2] * v[k2].y * f;
        }
        float dt = Det3(m0, m1, m2);
        if (abs(dt) < 1e-6) {   // too few zones to fit a slope: a plain average
            if (m0.x < 1e-4) { fit = false; break; }
            ax = float3(bx.x / m0.x, 0, 0);
            ay = float3(by.x / m0.x, 0, 0);
        } else {   // Cramer's rule
            ax = float3(Det3(bx, m1, m2), Det3(m0, bx, m2), Det3(m0, m1, bx)) / dt;
            ay = float3(Det3(by, m1, m2), Det3(m0, by, m2), Det3(m0, m1, by)) / dt;
        }
        [unroll] for (int k3 = 0; k3 < GRID_X * GRID_Y; k3++) {
            float3 f = float3(1.0, q[k3]);
            float e = length(v[k3] - float2(dot(ax, f), dot(ay, f))) / 1.5;
            w[k3] = c[k3] / (1.0 + e * e);
        }
    }
    float wsum = 0;
    [unroll] for (int k4 = 0; k4 < GRID_X * GRID_Y; k4++) wsum += w[k4];
    int idx = me.y * GRID_X + me.x;
    float4 o = float4(v[idx], c[idx], 0);
    if (fit) {
        float3 f = float3(1.0, q[idx]);
        float2 mdl = float2(dot(ax, f), dot(ay, f));
        if (!(c[idx] > 0.3 && length(v[idx] - mdl) < 2.0)) o = float4(mdl, saturate(wsum / 4.0), 0);
    }
    return o;
}

// the camera's motion at a spot of the screen (0..1 coordinates): interpolated between the zones' centres (t: fit)
float4 GlobalAt(Texture2D t, float2 uv) {
    float2 f = clamp(uv * float2(GRID_X, GRID_Y) - 0.5, float2(0, 0), float2(GRID_X - 1, GRID_Y - 1));
    int2 i = min(int2(f), int2(GRID_X - 2, GRID_Y - 2));
    float2 a = f - float2(i);
    return lerp(lerp(t.Load(int3(i, 0)), t.Load(int3(i + int2(1, 0), 0)), a.x),
                lerp(t.Load(int3(i + int2(0, 1), 0)), t.Load(int3(i + int2(1, 1), 0)), a.x), a.y);
}

// Block matching. Motion v means: what is at p now was at p - v in the previous frame.
// t0 = this frame's grey picture, t1 = the previous frame's, at the same level.
float Sad5(float c[25], int2 p, int2 d) {
    float s = 0;
    [unroll] for (int j = 0; j < 25; j++) s += abs(c[j] - LoadL(t1, p + int2(j % 5 - 2, j / 5 - 2) - d));
    return s;
}

float Sad3(float c[9], int2 p, int2 d) {
    float s = 0;
    [unroll] for (int j = 0; j < 9; j++) s += abs(c[j] - LoadL(t1, p + int2(j % 3 - 1, j / 3 - 1) - d));
    return s;
}

// grey between texels (bilinear by hand, the same maths as the Linux version)
float LoadLF(Texture2D t, float2 q) {
    float2 f = floor(q), a = q - f;
    int2 i = int2(f);
    return lerp(lerp(LoadL(t, i), LoadL(t, i + int2(1, 0)), a.x), lerp(LoadL(t, i + int2(0, 1)), LoadL(t, i + int2(1, 1)), a.x), a.y);
}

float Sad3F(float c[9], int2 p, float2 d) {
    float s = 0;
    [unroll] for (int j = 0; j < 9; j++) s += abs(c[j] - LoadLF(t1, float2(p + int2(j % 3 - 1, j / 3 - 1)) - d));
    return s;
}

// How much detail a block has (mean distance from its average): without detail, matching only finds noise.
float Contrast25(float c[25]) {
    float m = 0;
    [unroll] for (int j = 0; j < 25; j++) m += c[j];
    m /= 25.0;
    float s = 0;
    [unroll] for (int k = 0; k < 25; k++) s += abs(c[k] - m);
    return s / 25.0;
}

float Contrast9(float c[9]) {
    float m = 0;
    [unroll] for (int j = 0; j < 9; j++) m += c[j];
    m /= 9.0;
    float s = 0;
    [unroll] for (int k = 0; k < 9; k++) s += abs(c[k] - m);
    return s / 9.0;
}

// What the previous frame's motion says for this spot, in this level's texels (motion barely changes in 5 ms).
int2 Temporal(int2 p) {
    uint w, h;
    t3.GetDimensions(w, h);
    int2 q = clamp(int2((float2(p) + 0.5) * level), int2(0, 0), int2(w, h) - 1);
    return int2(round(t3.Load(int3(q, 0)).xy / level));
}

// The motion found at the next coarser level (t2), doubled for this level.
int2 Predicted(int2 p) {
    uint w, h;
    t2.GetDimensions(w, h);
    int2 q = clamp(p / 2, int2(0, 0), int2(w, h) - 1);
    return int2(round(t2.Load(int3(q, 0)).xy * 2.0));
}

int2 PredictedAt(int2 q) {   // a neighbour's prediction, for blocks on the edge of two motions
    uint w, h;
    t2.GetDimensions(w, h);
    q = clamp(q, int2(0, 0), int2(w, h) - 1);
    return int2(round(t2.Load(int3(q, 0)).xy * 2.0));
}

// The camera's overall motion, carried down the pyramid in .zw of the motion pictures (full-size pixels, already
// scaled by its confidence): at the coarser level's spot (t2), in full-size pixels, and in this level's texels.
float2 GlobalFull(int2 p) {
    uint w, h;
    t2.GetDimensions(w, h);
    return t2.Load(int3(clamp(p / 2, int2(0, 0), int2(w, h) - 1), 0)).zw;
}

// coarsest level (1/32): search within 4 texels (= 128 screen px) around the camera's overall motion (t2: found at
// 1/8 size, with its confidence); costs grow with the distance from it, so flat or repetitive blocks follow the camera
float4 MotionCoarse(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float c[25];
    [unroll] for (int j = 0; j < 25; j++) c[j] = LoadL(t0, p + int2(j % 5 - 2, j / 5 - 2));
    float4 g = GlobalAt(t2, pos.xy / srcSize);   // the camera's motion here (t2: the zones' fit, 1/8-size pixels)
    float2 gv = g.xy * 0.25 * g.z;
    int2 gc = int2(round(gv));
    float best = Sad5(c, p, int2(0, 0)) + lambda * 25.0 * length(gv);
    int2 bd = int2(0, 0);
    [loop] for (int dy = -4; dy <= 4; dy++) {
        [loop] for (int dx = -4; dx <= 4; dx++) {
            int2 d = gc + int2(dx, dy);
            float s = Sad5(c, p, d) + lambda * 25.0 * length(float2(d) - gv);
            if (s < best) { best = s; bd = d; }
        }
    }
    int2 tc = Temporal(p);   // fast flicks can go past the search range: last frame's motion is tried too
    float st = Sad5(c, p, tc) + lambda * 25.0 * 0.5 * length(float2(tc) - gv);
    if (st < best) bd = tc;
    return float4(float2(bd), g.xy * 8.0 * g.z);   // .zw: the overall motion in full-size pixels
}

// middle levels: refine the prediction from the coarser level within 2 texels
float4 MotionRefine(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    int2 pred = Predicted(p);
    float2 gfull = GlobalFull(p), gl = gfull / (4.0 * level);
    bool useG = dot(gfull, gfull) > 1e-4;
    float2 centre = useG ? gl : float2(pred);   // costs are measured from the camera's motion when it is clear
    float c[25];
    [unroll] for (int j = 0; j < 25; j++) c[j] = LoadL(t0, p + int2(j % 5 - 2, j / 5 - 2));
    if (Contrast25(c) < 0.006) return float4(useG ? gl : float2(pred), gfull);   // flat
    float best = 1e9;
    int2 bd = pred;
    [loop] for (int dy = -2; dy <= 2; dy++) {
        [loop] for (int dx = -2; dx <= 2; dx++) {
            int2 d = pred + int2(dx, dy);
            float s = Sad5(c, p, d) + lambda * 25.0 * length(float2(d) - centre);
            if (s < best) { best = s; bd = d; }
        }
    }
    // the neighbours' predictions, last frame's motion and the camera's motion, each at a small cost
    int2 q = p / 2, off = (p & 1) * 2 - 1;
    int2 cand[5] = {PredictedAt(q + int2(off.x, 0)), PredictedAt(q + int2(0, off.y)), PredictedAt(q + off), Temporal(p),
                    int2(round(gl))};
    [unroll] for (int k = 0; k < 5; k++) {
        float s = Sad5(c, p, cand[k]) + lambda * 25.0 * (0.25 + length(float2(cand[k]) - centre));
        if (s < best) { best = s; bd = cand[k]; }
    }
    // standing still wins ties (HUD, things the camera follows), but not for free while the camera clearly moves
    float tie = dot(float2(pred), float2(pred)) <= 2.0 ? 25.0 * 0.002 : 0.0;
    float zero = Sad5(c, p, int2(0, 0)) + (useG ? lambda * 25.0 * length(centre) : 0.0);
    if (zero <= best + tie) bd = int2(0, 0);
    return float4(float2(bd), gfull);
}

// finest level (1/4): refine within 1 texel, then to a fraction of a texel (parabola through the costs)
float4 MotionFine(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    int2 pred = Predicted(p);
    float2 gfull = GlobalFull(p), gl = gfull / 4.0;
    bool useG = dot(gfull, gfull) > 1e-4;
    float c[9];
    [unroll] for (int j = 0; j < 9; j++) c[j] = LoadL(t0, p + int2(j % 3 - 1, j / 3 - 1));
    float con = Contrast9(c);
    // .z = 1: this block matched (a vector to trust); 0: a stand-in, which the next pass replaces with what the
    // trusted blocks around it say
    if (con < 0.006) return float4(useG ? gl : float2(pred), 0, 0);
    float best = 1e9;
    int2 bd = pred;
    [loop] for (int dy = -1; dy <= 1; dy++) {
        [loop] for (int dx = -1; dx <= 1; dx++) {
            float s = Sad3(c, p, pred + int2(dx, dy)) + lambda * 9.0 * length(float2(dx, dy));
            if (s < best) { best = s; bd = pred + int2(dx, dy); }
        }
    }
    int2 q = p / 2, off = (p & 1) * 2 - 1;
    int2 cand[5] = {PredictedAt(q + int2(off.x, 0)), PredictedAt(q + int2(0, off.y)), PredictedAt(q + off), Temporal(p),
                    int2(round(gl))};
    [unroll] for (int k = 0; k < 5; k++) {
        float s = Sad3(c, p, cand[k]) + lambda * 9.0 * (0.25 + length(float2(cand[k] - pred)));
        if (s < best) { best = s; bd = cand[k]; }
    }
    float tie = dot(float2(pred), float2(pred)) <= 2.0 ? 9.0 * 0.002 : 0.0;
    float b0 = Sad3(c, p, bd);
    if (Sad3(c, p, int2(0, 0)) <= b0 + tie) { bd = int2(0, 0); b0 = Sad3(c, p, bd); }
    if (useG) {
        float good = 9.0 * con * 0.4;   // only a close match counts as one: fine detail that matches nowhere is noise
        // the camera's motion itself, between texels: a thin repeating detail (a fence bar is one texel wide here)
        // only matches at its exact shift
        float sg = Sad3F(c, p, gl);
        if (sg + lambda * 9.0 * 0.25 < best && sg < b0 && sg < good) return float4(gl, 1, 0);
        // A repeating pattern (fence, bricks, tiles) moving with the camera also matches one period further away, and
        // then just as well one period the other way: if the mirror image of the guess around the camera's motion
        // matches about as well, the guess is a look-alike and the camera's motion is the real one. Something really
        // moving on its own (or standing still, like the HUD) has no such twin.
        if (length(float2(bd) - gl) > 1.5 && b0 < good) {
            int2 m = int2(round(2.0 * gl - float2(bd)));
            float sm = min(Sad3(c, p, m), min(min(Sad3(c, p, m + int2(1, 0)), Sad3(c, p, m - int2(1, 0))),
                                              min(Sad3(c, p, m + int2(0, 1)), Sad3(c, p, m - int2(0, 1)))));
            int2 u = int2(round(normalize(float2(bd) - gl) * 2.0));
            float sref = 0.5 * (Sad3(c, p, bd + u) + Sad3(c, p, bd - u));
            if (sm - b0 < 0.35 * max(sref - b0, 0.0) + 9.0 * 0.004) return float4(gl, 1, 0);
        }
    }
    // No real match anywhere (smoke, sparks, rain, a flash, the game's own frame blending: the block looks different
    // from one frame to the next): the guess is noise, and noise vectors smear blocks of the picture in random
    // directions. Such a block is a stand-in: the trusted blocks around it decide (the camera's motion, or nothing
    // when it is unclear, if none is trusted).
    if (b0 > 0.9 * 9.0 * con) return float4(useG ? gl : float2(0, 0), 0, 0);
    if (bd.x == 0 && bd.y == 0) return float4(0, 0, 1, 0);
    float xm = Sad3(c, p, bd + int2(-1, 0)), xp = Sad3(c, p, bd + int2(1, 0));
    float ym = Sad3(c, p, bd + int2(0, -1)), yp = Sad3(c, p, bd + int2(0, 1));
    float2 sub = float2(0, 0);
    float dxn = xm - 2.0 * b0 + xp, dyn = ym - 2.0 * b0 + yp;
    if (dxn > 1e-4) sub.x = clamp(0.5 * (xm - xp) / dxn, -0.5, 0.5);
    if (dyn > 1e-4) sub.y = clamp(0.5 * (ym - yp) / dyn, -0.5, 0.5);
    return float4(float2(bd) + sub, 1, 0);
}

float2 Med3(float2 a, float2 b, float2 c) { return max(min(a, b), min(max(a, b), c)); }

float2 LoadM(int2 p) {
    return t0.Load(int3(clamp(p, int2(0, 0), int2(srcSize) - 1), 0)).xy;
}

float4 LoadM4(int2 p) {
    return t0.Load(int3(clamp(p, int2(0, 0), int2(srcSize) - 1), 0));
}

float2 Median(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float4 me = LoadM4(p);
    if (me.z > 0.5) {   // a trusted vector: removes strays, median of the 3x3 neighbourhood (of the row medians)
        float2 r0 = Med3(LoadM(p + int2(-1, -1)), LoadM(p + int2(0, -1)), LoadM(p + int2(1, -1)));
        float2 r1 = Med3(LoadM(p + int2(-1, 0)), LoadM(p), LoadM(p + int2(1, 0)));
        float2 r2 = Med3(LoadM(p + int2(-1, 1)), LoadM(p + int2(0, 1)), LoadM(p + int2(1, 1)));
        return Med3(r0, r1, r2);
    }
    // a stand-in: the median of the trusted vectors within 2 texels (8 px), if there are enough of them
    float xs[25], ys[25];
    int n = 0;
    [unroll] for (int j = 0; j < 25; j++) {
        float4 v = LoadM4(p + int2(j % 5 - 2, j / 5 - 2));
        if (v.z > 0.5) { xs[n] = v.x; ys[n] = v.y; n++; }
    }
    if (n < 4) return me.xy;
    [loop] for (int i = 1; i < n; i++) {
        float kx = xs[i], ky = ys[i];
        int k = i - 1;
        [loop] while (k >= 0 && xs[k] > kx) { xs[k + 1] = xs[k]; k--; }
        xs[k + 1] = kx;
        k = i - 1;
        [loop] while (k >= 0 && ys[k] > ky) { ys[k + 1] = ys[k]; k--; }
        ys[k + 1] = ky;
    }
    return float2(xs[n / 2], ys[n / 2]);
}

// smooths the field without mixing different motions: neighbours count less the more their motion differs
float2 Smooth(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float2 vc = LoadM(p);
    float2 acc = float2(0, 0);
    float wsum = 0, wall = 0;
    [unroll] for (int j = 0; j < 25; j++) {
        int2 o = int2(j % 5 - 2, j / 5 - 2);
        float2 v = LoadM(p + o * 2);
        float2 dv = v - vc;
        float ws = exp(-dot(float2(o), float2(o)) * 0.1);
        float w = exp(-dot(dv, dv) * 0.35) * ws;
        acc += v * w;
        wsum += w;
        wall += ws;
    }
    // how much the neighbourhood agrees with this motion (1 = all the same): a lone, disagreeing vector is shrunk
    return acc / wsum * smoothstep(0.3, 0.6, wsum / wall);
}

// steadies the field over time where it agrees with the previous frame (t1)
float2 Steady(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float2 v = LoadM(p);
    float2 vp = t1.Load(int3(p, 0)).xy;
    float2 dv = v - vp;
    return dot(dv, dv) < 4.0 ? lerp(vp, v, 0.6) : v;
}

// lets the blur of a moving thing spread a little past its edge, as a real shutter does: the longest vector around
float2 Dilate(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float2 best = LoadM(p);
    float bl = dot(best, best);
    [unroll] for (int j = 0; j < 9; j++) {
        float2 v = LoadM(p + int2(j % 3 - 1, j / 3 - 1));
        float l = dot(v, v);
        if (l > bl * 1.5) { best = v; bl = l; }
    }
    return best;
}

float IGN(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }

// How well colour c at uv matches where the motion says it came from in the previous frame (1 = it followed).
float Follows(float3 c, float2 uv, float2 back) {
    float e = length(c - t1.SampleLevel(sLin, uv - back, 0).rgb);
    return 1.0 - smoothstep(0.07, 0.18, e);
}

// t0 = this frame (full size), t1 = previous frame, t2 = motion (1/4 size, in 1/4-size texels)
// Draws only where the picture moves, premultiplied: elsewhere the live game shows through.
// Only pixels that really followed the estimated motion are blurred, and only such pixels are blended in: things that
// move on their own (rain, particles, effects drawn over the scene) stay sharp and are not smeared into the scene.
float4 Composite(float4 pos : SV_Position) : SV_Target {
    float2 inv = 1.0 / dstSize;
    float2 uv = pos.xy * inv;
    float2 vf = t2.SampleLevel(sLin, uv, 0).xy * 4.0;   // this frame's motion, in pixels
    float2 v = vf * amount;
    float len = length(v);
    if (len > maxLen) { v *= maxLen / len; len = maxLen; }
    if (len < 1.0) return float4(0, 0, 0, 0);
    int2 ip = int2(pos.xy);
    float3 c0 = t0.Load(int3(ip, 0)).rgb;
    float3 d = abs(c0 - t1.Load(int3(ip, 0)).rgb);
    d = max(d, abs(t0.Load(int3(ip + int2(2, 0), 0)).rgb - t1.Load(int3(ip + int2(2, 0), 0)).rgb));
    d = max(d, abs(t0.Load(int3(ip - int2(2, 0), 0)).rgb - t1.Load(int3(ip - int2(2, 0), 0)).rgb));
    d = max(d, abs(t0.Load(int3(ip + int2(0, 2), 0)).rgb - t1.Load(int3(ip + int2(0, 2), 0)).rgb));
    d = max(d, abs(t0.Load(int3(ip - int2(0, 2), 0)).rgb - t1.Load(int3(ip - int2(0, 2), 0)).rgb));
    float moving = saturate(max(d.r, max(d.g, d.b)) * 25.0 - 0.1);   // the HUD and still things: 0
    float a = saturate((len - 1.0) * 0.5) * moving * fade;
    if (a < 0.004) return float4(0, 0, 0, 0);
    // this pixel: did it come from where the motion says? (best of 5 nearby positions: tolerates small errors)
    float2 back = vf * inv;
    float f = Follows(c0, uv, back);
    f = max(f, Follows(c0, uv, back + float2(inv.x, 0)));
    f = max(f, Follows(c0, uv, back - float2(inv.x, 0)));
    f = max(f, Follows(c0, uv, back + float2(0, inv.y)));
    f = max(f, Follows(c0, uv, back - float2(0, inv.y)));
    a *= f;
    if (a < 0.004) return float4(0, 0, 0, 0);
    int n = clamp((int)ceil(len * 0.4), 6, (int)maxN);   // jittered per pixel: 24 samples look smooth even on long streaks
    float jit = IGN(pos.xy + seed);
    float3 acc = float3(0, 0, 0);
    float wsum = 0;
    [loop] for (int i = 0; i < n; i++) {
        float t = (i + jit) / n - 0.5;   // centred on the pixel, like a shutter
        float2 q = uv + v * t * inv;
        float3 c = t0.SampleLevel(sLin, q, 0).rgb;
        float w = Follows(c, q, back) + 0.02;   // samples that moved differently (rain...) are left out
        acc += c * w;
        wsum += w;
    }
    a *= smoothstep(0.15, 0.5, wsum / n);   // too few samples agree: leave the pixel as it is
    if (a < 0.004) return float4(0, 0, 0, 0);
    return float4(acc / wsum * a, a);
}
)";

typedef HRESULT(WINAPI* D3DCompile_t)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT,
                                       ID3DBlob**, ID3DBlob**);

// ---------------------------------------------------------------- GPU

struct Tex {
    ID3D11Texture2D* t = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    int w = 0, h = 0;
};

#define LEVELS 4   // grey pyramid: 1/4, 1/8, 1/16, 1/32 of the screen

enum { PS_LUMA_COLOR, PS_LUMA_DOWN, PS_LUMA_SOFT, PS_FRAME_DIFF, PS_GLOBAL, PS_GLOBAL_PICK, PS_GLOBAL_FIT, PS_COARSE,
       PS_REFINE, PS_FINE, PS_MEDIAN, PS_SMOOTH, PS_STEADY, PS_DILATE, PS_COMPOSITE, PS_COUNT };
static const char* kPsNames[PS_COUNT] = {"LumaFromColor", "LumaDown",     "LumaSoft",   "FrameDiff", "Global",
                                         "GlobalPick",    "GlobalFit",    "MotionCoarse", "MotionRefine", "MotionFine",
                                         "Median",        "Smooth",       "Steady",     "Dilate",    "Composite"};

struct Params { float srcW, srcH, dstW, dstH, amount, maxLen, lambda, seed, level, fade, maxN, pad; };

// Adapting to the game, frame by frame:
// - the trail follows the camera's speed, not the frame rate: the motion between two pictures is scaled to the time
//   between them (a 1/120 s "shutter" at 100%), so the blur looks the same at 60, 126 or 240 FPS and does not get
//   long and smeary when the game slows down or a picture is skipped;
// - when the GPU is so busy with the game that the blur comes out late, it fades out instead of drawing pictures that
//   no longer match the game underneath (that looks like a glitch), and comes back as soon as it keeps up.
// - the blur is drawn over the game one picture late (it is made from the picture Windows hands over): at a low frame
//   rate that gap gets big and a moving scene shows a second, shifted copy (a "mirror" look), so below about 50 FPS the
//   blur fades and below 30 it is off; a PC that struggles also gets a lighter blur (fewer samples).
static float g_amountScale = 1.0f, g_fade = 1.0f;
static int g_maxSamples = 24;
static int g_fadeReason;   // why the blur is reduced: 0 not, 1 the game's frame rate is low, 2 the GPU is too busy

struct Gpu {
    HMONITOR monitor = nullptr;
    int w = 0, h = 0;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGIOutputDuplication* dupl = nullptr;
    IDXGISwapChain1* swap = nullptr;
    IDCompositionDevice* dcomp = nullptr;
    IDCompositionTarget* target = nullptr;
    IDCompositionVisual* visual = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps[PS_COUNT] = {};
    ID3D11Buffer* cb = nullptr;
    ID3D11SamplerState* lin = nullptr;
    Tex cur, prev;                    // full-size colour: this frame, the previous one
    Tex luma[2][LEVELS];              // grey pyramids, swapped each frame
    Tex soft[2];                      // smoothed 1/8-size grey, for the camera's overall motion (swapped like luma)
    Tex glob;                         // that motion in 4 x 3 zones: how well each of 25 x 25 shifts matches
    Tex gfit;                         // ... the zones' motions made into one smooth motion
    Tex diff;                         // 1 if the new picture differs from the last one
    ID3D11Texture2D* diffRead = nullptr;   // ... read back by the CPU
    ID3D11Query* tq[4][3] = {};       // GPU timing (disjoint, begin, end), a few frames in flight
    int tqNext = 0;
    double gpuMs = 0;
    int gpuN = 0;
    unsigned repeats = 0;             // repeated pictures skipped
    LONGLONG lastPicture = 0;         // when the last processed picture was shown on the desktop (QPC)
    double dtAvg = 1.0 / 120, spanAvg = 0;   // time between pictures, GPU time of the blur (smoothed, seconds)
    double lagAvg = 0;                // from the picture reaching the desktop to the blur being handed to Windows
    Tex gmv[2];                       // ... each zone's best shift and how sure it is (this frame's, the last one's)
    Tex motion[LEVELS], med, smooth;  // motion at each level, cleaned, smoothed
    Tex fin[2];                       // steadied over time: this frame's and the previous one's
    Tex dil;                          // spread past edges, for drawing
    int finIdx = 0;
    int lumaIdx = 0;
    bool havePrev = false;
    LONGLONG lastFrame = 0;
    unsigned frameNo = 0;
};
static Gpu g;
// The version: the build number decides which is newer (the update check compares it with the one published on
// GitHub next to the downloads); the name is what people see. Both must match the VERSION file (CI checks it).
#define SB_BUILD 19
#define SB_VERSION L"1.9 alpha"

static HWND g_overlay;
static LARGE_INTEGER g_freq;

static void FreeTex(Tex& x) { Release(x.rtv); Release(x.srv); Release(x.t); x.w = x.h = 0; }

static bool MakeTex(Tex& x, int w, int h, DXGI_FORMAT f, bool rt) {
    D3D11_TEXTURE2D_DESC d = {};
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = f;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rt ? D3D11_BIND_RENDER_TARGET : 0);
    x.w = w;
    x.h = h;
    if (FAILED(g.dev->CreateTexture2D(&d, nullptr, &x.t))) return false;
    if (FAILED(g.dev->CreateShaderResourceView(x.t, nullptr, &x.srv))) return false;
    if (rt && FAILED(g.dev->CreateRenderTargetView(x.t, nullptr, &x.rtv))) return false;
    return true;
}

static void FreeGpu() {
    if (g.dupl) g.dupl->ReleaseFrame();
    Release(g.dupl);
    Release(g.visual);
    Release(g.target);
    Release(g.dcomp);
    Release(g.swap);
    FreeTex(g.cur);
    FreeTex(g.prev);
    for (auto& set : g.luma)
        for (auto& t : set) FreeTex(t);
    for (auto& t : g.motion) FreeTex(t);
    FreeTex(g.soft[0]);
    FreeTex(g.soft[1]);
    FreeTex(g.glob);
    FreeTex(g.gfit);
    FreeTex(g.diff);
    Release(g.diffRead);
    for (auto& q : g.tq)
        for (auto& x : q) Release(x);
    g.tqNext = 0;
    FreeTex(g.gmv[0]);
    FreeTex(g.gmv[1]);
    FreeTex(g.med);
    FreeTex(g.smooth);
    FreeTex(g.fin[0]);
    FreeTex(g.fin[1]);
    FreeTex(g.dil);
    Release(g.lin);
    Release(g.cb);
    for (auto& p : g.ps) Release(p);
    Release(g.vs);
    Release(g.ctx);
    Release(g.dev);
    g.monitor = nullptr;
    g.havePrev = false;
    g.lastPicture = 0;
    g.spanAvg = 0;
    g.lagAvg = 0;
    g_fade = 1.0f;
}

static ID3DBlob* Compile(D3DCompile_t compile, const char* entry, const char* profile) {
    // compiled once per run (that takes about a second); every later set-up reuses the result
    static struct { const char* entry; ID3DBlob* code; } cache[PS_COUNT + 1];
    for (auto& c : cache)
        if (c.entry == entry && c.code) { c.code->AddRef(); return c.code; }
    ID3DBlob *code = nullptr, *err = nullptr;
    HRESULT hr = compile(kShaders, sizeof(kShaders) - 1, "blur", nullptr, nullptr, entry, profile,
                         1 << 15 /* D3DCOMPILE_OPTIMIZATION_LEVEL3 */, 0, &code, &err);
    if (FAILED(hr))
        Log("shader %s failed 0x%08lx: %.400s", entry, (unsigned long)hr, err ? (const char*)err->GetBufferPointer() : "");
    Release(err);
    if (code)
        for (auto& c : cache)
            if (!c.code) { c.entry = entry; c.code = code; code->AddRef(); break; }
    return code;
}

// The GPU device and the desktop capture for this monitor. On laptops with two GPUs (Intel/AMD + NVIDIA) more than one
// adapter can list the monitor and only one of them can capture it, so each one is tried. On HDR desktops the picture
// is asked for in ordinary 8-bit colour.
static bool OpenCapture(HMONITOR mon, IDXGIAdapter1** pa) {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory))) {
        swprintf_s(g_failText, L"DXGI");
        return false;
    }
    bool found = false, ok = false;
    HRESULT last = S_OK;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; !ok && factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++) {
        DXGI_ADAPTER_DESC1 ad = {};
        adapter->GetDesc1(&ad);
        IDXGIOutput* o = nullptr;
        for (UINT i = 0; !ok && adapter->EnumOutputs(i, &o) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_OUTPUT_DESC od;
            IDXGIOutput1* out1 = nullptr;
            if (SUCCEEDED(o->GetDesc(&od)) && od.Monitor == mon) o->QueryInterface(__uuidof(IDXGIOutput1), (void**)&out1);
            Release(o);
            if (!out1) continue;
            found = true;
            D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
            HRESULT hr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &fl,
                                           1, D3D11_SDK_VERSION, &g.dev, nullptr, &g.ctx);
            if (SUCCEEDED(hr)) {
                IDXGIOutput5* out5 = nullptr;
                out1->QueryInterface(__uuidof(IDXGIOutput5), (void**)&out5);
                bool tried = out5 != nullptr;
                if (out5) {
                    DXGI_FORMAT fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
                    hr = out5->DuplicateOutput1(g.dev, 0, 1, &fmt, &g.dupl);
                    Release(out5);
                }
                if (!tried || FAILED(hr)) hr = out1->DuplicateOutput(g.dev, &g.dupl);
            }
            if (SUCCEEDED(hr)) {
                ok = true;
                adapter->AddRef();
                *pa = adapter;
                Log("InitGpu: capturing on %ls", ad.Description);
            } else {
                last = hr;
                Log("InitGpu: capture on %ls failed 0x%08lx", ad.Description, (unsigned long)hr);
                Release(g.dupl);
                Release(g.ctx);
                Release(g.dev);
            }
            Release(out1);
        }
        Release(adapter);
    }
    Release(factory);
    if (!found) {
        Log("InitGpu: no DXGI output for this monitor");
        swprintf_s(g_failText, TR(L"monitor non trovato", L"monitor not found"));
    } else if (!ok) {
        swprintf_s(g_failText, TR(L"la cattura dello schermo non parte (errore 0x%08lX)", L"screen capture does not start (error 0x%08lX)"),
                   (unsigned long)last);
    }
    return ok;
}

// Sets everything up for one monitor: the GPU it is connected to, the capture, the window on top.
static bool InitGpu(HMONITOR mon) {
    FreeGpu();
    IDXGIAdapter1* adapter = nullptr;
    if (!OpenCapture(mon, &adapter)) return false;

    static D3DCompile_t compile;
    if (!compile) {
        HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
        if (m) compile = (D3DCompile_t)(void*)GetProcAddress(m, "D3DCompile");
    }
    bool ok = false;
    do {
        HRESULT hr = S_OK;
        swprintf_s(g_failText, TR(L"errore nel preparare la scheda video", L"graphics set-up error"));
        IDXGIDevice1* dxgiDev = nullptr;
        g.dev->QueryInterface(__uuidof(IDXGIDevice1), (void**)&dxgiDev);
        if (!dxgiDev) break;
        dxgiDev->SetMaximumFrameLatency(1);   // never queue frames: every one shown as soon as it is ready
        HRESULT pr = dxgiDev->SetGPUThreadPriority(7);   // ahead of the game's work, so the blur is never late
        if (FAILED(pr)) pr = dxgiDev->SetGPUThreadPriority(0);
        Log("InitGpu: GPU priority %s", SUCCEEDED(pr) ? "raised" : "normal");
        DXGI_OUTDUPL_DESC dd;
        g.dupl->GetDesc(&dd);
        if (dd.Rotation != DXGI_MODE_ROTATION_IDENTITY && dd.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED) {
            Log("InitGpu: rotated monitor, not supported");
            swprintf_s(g_failText, TR(L"monitor ruotato (verticale): non supportato", L"rotated (portrait) monitor: not supported"));
            Release(dxgiDev);
            break;
        }
        g.w = dd.ModeDesc.Width;
        g.h = dd.ModeDesc.Height;
        Log("InitGpu: capture %dx%d", g.w, g.h);

        if (!compile) {
            Log("InitGpu: d3dcompiler_47.dll not found");
            swprintf_s(g_failText, TR(L"manca d3dcompiler_47.dll (aggiorna Windows)", L"d3dcompiler_47.dll missing (update Windows)"));
            Release(dxgiDev);
            break;
        }
        bool shadersOk = true;
        ID3DBlob* b = Compile(compile, "VS", "vs_5_0");
        if (!b || FAILED(g.dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g.vs))) shadersOk = false;
        Release(b);
        for (int i = 0; i < PS_COUNT && shadersOk; i++) {
            b = Compile(compile, kPsNames[i], "ps_5_0");
            if (!b || FAILED(g.dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g.ps[i])))
                shadersOk = false;
            Release(b);
        }
        if (!shadersOk) {
            swprintf_s(g_failText, TR(L"gli shader non si compilano (vedi il diario)", L"shaders do not compile (see the log)"));
            Release(dxgiDev);
            break;
        }
        D3D11_BUFFER_DESC bd = {sizeof(Params), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(g.dev->CreateBuffer(&bd, nullptr, &g.cb)) || FAILED(g.dev->CreateSamplerState(&sd, &g.lin))) {
            Release(dxgiDev);
            break;
        }
        bool texOk = MakeTex(g.cur, g.w, g.h, DXGI_FORMAT_B8G8R8A8_UNORM, false) &&
                     MakeTex(g.prev, g.w, g.h, DXGI_FORMAT_B8G8R8A8_UNORM, false);
        int lw = (g.w + 3) / 4, lh = (g.h + 3) / 4;
        for (int l = 0; l < LEVELS && texOk; l++) {
            texOk = MakeTex(g.luma[0][l], lw, lh, DXGI_FORMAT_R16_FLOAT, true) &&
                    MakeTex(g.luma[1][l], lw, lh, DXGI_FORMAT_R16_FLOAT, true) &&
                    MakeTex(g.motion[l], lw, lh, DXGI_FORMAT_R16G16B16A16_FLOAT, true);   // .zw: camera motion
            lw = (lw + 1) / 2;
            lh = (lh + 1) / 2;
        }
        int mw = g.motion[0].w, mh = g.motion[0].h;
        texOk = texOk && MakeTex(g.med, mw, mh, DXGI_FORMAT_R16G16_FLOAT, true) &&
                MakeTex(g.smooth, mw, mh, DXGI_FORMAT_R16G16_FLOAT, true) &&
                MakeTex(g.fin[0], mw, mh, DXGI_FORMAT_R16G16_FLOAT, true) &&
                MakeTex(g.fin[1], mw, mh, DXGI_FORMAT_R16G16_FLOAT, true) &&
                MakeTex(g.dil, mw, mh, DXGI_FORMAT_R16G16_FLOAT, true) &&
                MakeTex(g.soft[0], g.luma[0][1].w, g.luma[0][1].h, DXGI_FORMAT_R16_FLOAT, true) &&
                MakeTex(g.soft[1], g.luma[0][1].w, g.luma[0][1].h, DXGI_FORMAT_R16_FLOAT, true) &&
                MakeTex(g.glob, 25 * 4, 25 * 3, DXGI_FORMAT_R32_FLOAT, true) &&
                MakeTex(g.gfit, 4, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, true) &&
                MakeTex(g.diff, 1, 1, DXGI_FORMAT_R32_FLOAT, true) &&
                MakeTex(g.gmv[0], 4, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, true) &&
                MakeTex(g.gmv[1], 4, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        if (texOk) {   // no motion known yet
            float zero[4] = {0, 0, 0, 0};
            g.ctx->ClearRenderTargetView(g.fin[0].rtv, zero);
            g.ctx->ClearRenderTargetView(g.fin[1].rtv, zero);
            g.ctx->ClearRenderTargetView(g.gmv[0].rtv, zero);
            g.ctx->ClearRenderTargetView(g.gmv[1].rtv, zero);
        }
        if (texOk) {
            D3D11_TEXTURE2D_DESC rd = {};
            rd.Width = rd.Height = 1;
            rd.MipLevels = rd.ArraySize = 1;
            rd.Format = DXGI_FORMAT_R32_FLOAT;
            rd.SampleDesc.Count = 1;
            rd.Usage = D3D11_USAGE_STAGING;
            rd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            texOk = SUCCEEDED(g.dev->CreateTexture2D(&rd, nullptr, &g.diffRead));
        }
        if (!texOk) { Log("InitGpu: textures failed"); Release(dxgiDev); break; }

        // the window's picture: a swap chain composed by DirectComposition, with real transparency
        IDXGIFactory2* f2 = nullptr;
        adapter->GetParent(__uuidof(IDXGIFactory2), (void**)&f2);
        if (!f2) { Release(dxgiDev); break; }
        DXGI_SWAP_CHAIN_DESC1 sc = {};
        sc.Width = g.w;
        sc.Height = g.h;
        sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        hr = f2->CreateSwapChainForComposition(g.dev, &sc, nullptr, &g.swap);
        Release(f2);
        if (FAILED(hr)) Log("InitGpu: CreateSwapChainForComposition failed 0x%08lx", (unsigned long)hr);
        if (SUCCEEDED(hr)) {
            hr = DCompositionCreateDevice(dxgiDev, __uuidof(IDCompositionDevice), (void**)&g.dcomp);
            if (FAILED(hr)) Log("InitGpu: DCompositionCreateDevice failed 0x%08lx", (unsigned long)hr);
        }
        Release(dxgiDev);
        if (FAILED(hr)) break;
        hr = g.dcomp->CreateTargetForHwnd(g_overlay, TRUE, &g.target);
        if (FAILED(hr)) { Log("InitGpu: CreateTargetForHwnd failed 0x%08lx", (unsigned long)hr); break; }
        if (FAILED(g.dcomp->CreateVisual(&g.visual))) break;
        g.visual->SetContent(g.swap);
        g.target->SetRoot(g.visual);
        g.dcomp->Commit();

        MONITORINFO mi = {sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        SetWindowPos(g_overlay, HWND_TOPMOST, mi.rcMonitor.left, mi.rcMonitor.top, g.w, g.h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g.monitor = mon;
        ok = true;
        Log("InitGpu: ready (motion field %dx%d)", g.motion[0].w, g.motion[0].h);
    } while (false);
    Release(adapter);
    if (!ok) FreeGpu();
    return ok;
}

// One full-screen pass: draws ps into rtv (dw x dh) reading up to three pictures.
static void Pass(ID3D11RenderTargetView* rtv, int dw, int dh, int ps, ID3D11ShaderResourceView* a,
                 ID3D11ShaderResourceView* b, ID3D11ShaderResourceView* c, int sw, int sh,
                 ID3D11ShaderResourceView* d = nullptr, float level = 1) {
    Params p = {(float)sw, (float)sh, (float)dw, (float)dh, g_amountPct / 100.0f * g_amountScale, (float)g_maxBlurPx, 0.004f,
                (float)(g.frameNo % 64) * 7.31f, level, g_fade, (float)g_maxSamples, 0};
    g.ctx->UpdateSubresource(g.cb, 0, nullptr, &p, 0, 0);
    ID3D11ShaderResourceView* none[4] = {};
    g.ctx->PSSetShaderResources(0, 4, none);   // a picture drawn into must not be bound for reading
    g.ctx->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp = {0, 0, (float)dw, (float)dh, 0, 1};
    g.ctx->RSSetViewports(1, &vp);
    g.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g.ctx->IASetInputLayout(nullptr);
    g.ctx->VSSetShader(g.vs, nullptr, 0);
    g.ctx->PSSetShader(g.ps[ps], nullptr, 0);
    g.ctx->PSSetConstantBuffers(0, 1, &g.cb);
    g.ctx->PSSetSamplers(0, 1, &g.lin);
    ID3D11ShaderResourceView* srv[4] = {a, b, c, d};
    g.ctx->PSSetShaderResources(0, 4, srv);
    g.ctx->Draw(3, 0);
}

static void Pass(Tex& dst, int ps, Tex* a, Tex* b, Tex* c, Tex* d = nullptr, float level = 1) {
    Pass(dst.rtv, dst.w, dst.h, ps, a ? a->srv : nullptr, b ? b->srv : nullptr, c ? c->srv : nullptr, a ? a->w : 0,
         a ? a->h : 0, d ? d->srv : nullptr, level);
}

// ---------------------------------------------------------------- testing: pictures of the result

static int g_dumps;
static LONGLONG g_lastProbe, g_lastDump;

static ID3D11Texture2D* Staging(ID3D11Texture2D* like) {
    D3D11_TEXTURE2D_DESC d;
    like->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    ID3D11Texture2D* s = nullptr;
    g.dev->CreateTexture2D(&d, nullptr, &s);
    if (s) g.ctx->CopyResource(s, like);
    return s;
}

static float Half(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? 65504.0f : ldexpf((float)(m | 1024), (int)e - 25);
    return s ? -v : v;
}

static void WriteBmp(const WCHAR* name, const uint8_t* bgra, int w, int h) {
    WCHAR path[MAX_PATH];
    swprintf_s(path, L"%s%s", g_dir, name);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    BITMAPFILEHEADER fh = {};
    BITMAPINFOHEADER ih = {};
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + w * h * 4;
    DWORD wr;
    WriteFile(f, &fh, sizeof(fh), &wr, nullptr);
    WriteFile(f, &ih, sizeof(ih), &wr, nullptr);
    WriteFile(f, bgra, w * h * 4, &wr, nullptr);
    CloseHandle(f);
}

// Called with the finished blur in the back buffer: every 250 ms looks at how much the picture moves, and while it
// moves a lot saves the game frame, the result as seen on screen, and the motion field (3 times, then stops).
static void DebugProbe(ID3D11Texture2D* back) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (now.QuadPart - g_lastProbe < g_freq.QuadPart / 4) return;
    g_lastProbe = now.QuadPart;
    ID3D11Texture2D* ms = Staging(g.dil.t);
    if (!ms) return;
    D3D11_MAPPED_SUBRESOURCE m;
    double sum = 0;
    int mw = g.dil.w, mh = g.dil.h;
    if (SUCCEEDED(g.ctx->Map(ms, 0, D3D11_MAP_READ, 0, &m))) {
        for (int y = 0; y < mh; y++) {
            const uint16_t* row = (const uint16_t*)((const uint8_t*)m.pData + y * m.RowPitch);
            for (int x = 0; x < mw; x++) sum += hypot(Half(row[2 * x]), Half(row[2 * x + 1])) * 4.0;
        }
        g.ctx->Unmap(ms, 0);
    }
    double mean = sum / (mw * (double)mh);
    if (mean < 6.0 || now.QuadPart - g_lastDump < g_freq.QuadPart * 3 / 2) { Release(ms); return; }
    g_lastDump = now.QuadPart;
    int n = ++g_dumps;
    Log("debug: saving pictures %d (mean motion %.1f px per frame)", n, mean);
    ID3D11Texture2D *cs = Staging(g.cur.t), *bs = Staging(back);
    D3D11_MAPPED_SUBRESOURCE cm, bm;
    if (cs && bs && SUCCEEDED(g.ctx->Map(cs, 0, D3D11_MAP_READ, 0, &cm))) {
        if (SUCCEEDED(g.ctx->Map(bs, 0, D3D11_MAP_READ, 0, &bm))) {
            uint8_t* game = (uint8_t*)malloc((size_t)g.w * g.h * 4);
            uint8_t* seen = (uint8_t*)malloc((size_t)g.w * g.h * 4);
            if (game && seen) {
                for (int y = 0; y < g.h; y++) {
                    const uint8_t* c = (const uint8_t*)cm.pData + y * cm.RowPitch;
                    const uint8_t* o = (const uint8_t*)bm.pData + y * bm.RowPitch;
                    for (int x = 0; x < g.w; x++) {
                        size_t i = ((size_t)y * g.w + x) * 4;
                        int a = o[x * 4 + 3];
                        for (int k = 0; k < 3; k++) {
                            game[i + k] = c[x * 4 + k];
                            seen[i + k] = (uint8_t)Clamp(o[x * 4 + k] + c[x * 4 + k] * (255 - a) / 255, 0, 255);
                        }
                        game[i + 3] = seen[i + 3] = 255;
                    }
                }
                WCHAR name[64];
                swprintf_s(name, L"test%d_gioco.bmp", n);
                WriteBmp(name, game, g.w, g.h);
                swprintf_s(name, L"test%d_motionblur.bmp", n);
                WriteBmp(name, seen, g.w, g.h);
            }
            free(game);
            free(seen);
            g.ctx->Unmap(bs, 0);
        }
        g.ctx->Unmap(cs, 0);
    }
    if (SUCCEEDED(g.ctx->Map(ms, 0, D3D11_MAP_READ, 0, &m))) {   // motion: red = x, green = y, grey = still
        uint8_t* pic = (uint8_t*)malloc((size_t)mw * mh * 4);
        if (pic) {
            for (int y = 0; y < mh; y++) {
                const uint16_t* row = (const uint16_t*)((const uint8_t*)m.pData + y * m.RowPitch);
                for (int x = 0; x < mw; x++) {
                    uint8_t* p = pic + ((size_t)y * mw + x) * 4;
                    p[0] = 128;
                    p[1] = (uint8_t)Clamp(128 + (int)(Half(row[2 * x + 1]) * 12), 0, 255);
                    p[2] = (uint8_t)Clamp(128 + (int)(Half(row[2 * x]) * 12), 0, 255);
                    p[3] = 255;
                }
            }
            WCHAR name[64];
            swprintf_s(name, L"test%d_movimento.bmp", n);
            WriteBmp(name, pic, mw, mh);
            free(pic);
        }
        g.ctx->Unmap(ms, 0);
    }
    Release(cs);
    Release(bs);
    Release(ms);
    if (g_dumps >= 4) {
        g_debugDump = false;
        WritePrivateProfileStringW(L"blur", L"debug_dump", L"0", g_iniPath);
        Log("debug: done, test pictures saved");
    }
}

// ---------------------------------------------------------------- one frame

// Waits up to timeoutMs for a new screen picture, works out the blur and shows it. False when the capture was lost.
static bool Step(UINT timeoutMs) {
    DXGI_OUTDUPL_FRAME_INFO fi;
    IDXGIResource* res = nullptr;
    HRESULT hr = g.dupl->AcquireNextFrame(timeoutMs, &fi, &res);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) return true;
    if (FAILED(hr)) { Log("AcquireNextFrame failed 0x%08lx", (unsigned long)hr); return false; }
    bool newPicture = fi.LastPresentTime.QuadPart != 0;   // not just a mouse move
    if (newPicture) {
        ID3D11Texture2D* tex = nullptr;
        res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex);
        if (tex) { g.ctx->CopyResource(g.cur.t, tex); tex->Release(); }
    }
    Release(res);
    g.dupl->ReleaseFrame();
    if (!newPicture) return true;
    g.frameNo++;
    LONGLONG shownAt = fi.LastPresentTime.QuadPart;

    // how long the GPU takes for the whole blur: timestamps around it, read a few frames later (no waiting)
    int qi = g.tqNext;
    g.tqNext = (g.tqNext + 1) % 4;
    if (!g.tq[qi][0]) {
        D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        g.dev->CreateQuery(&qd, &g.tq[qi][0]);
        qd.Query = D3D11_QUERY_TIMESTAMP;
        g.dev->CreateQuery(&qd, &g.tq[qi][1]);
        g.dev->CreateQuery(&qd, &g.tq[qi][2]);
    } else {   // this set was used 4 frames ago: its result is usually ready
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 b = 0, e = 0;
        if (g.ctx->GetData(g.tq[qi][0], &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            g.ctx->GetData(g.tq[qi][1], &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            g.ctx->GetData(g.tq[qi][2], &e, sizeof(e), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint &&
            dj.Frequency && e > b) {
            double span = (e - b) / (double)dj.Frequency;
            g.gpuMs += span * 1000.0;
            g.gpuN++;
            g.spanAvg += (span - g.spanAvg) * 0.25;
        }
    }
    bool timing = g.tq[qi][0] && g.tq[qi][1] && g.tq[qi][2];
    if (timing) { g.ctx->Begin(g.tq[qi][0]); g.ctx->End(g.tq[qi][1]); }

    // this frame's grey pyramid
    int L = g.lumaIdx, P = 1 - L;
    Pass(g.luma[L][0], PS_LUMA_COLOR, &g.cur, nullptr, nullptr);
    for (int l = 1; l < LEVELS; l++) Pass(g.luma[L][l], PS_LUMA_DOWN, &g.luma[L][l - 1], nullptr, nullptr);

    // The same picture again (the screen was redrawn, by this window too, without a new game frame: it happens whenever
    // the game runs slower than the monitor): nothing to do, and what is shown stays right. Working on it would see
    // "no motion" every other frame, making the blur flicker and confusing the next estimates.
    if (g.havePrev) {
        Pass(g.diff, PS_FRAME_DIFF, &g.luma[L][LEVELS - 1], &g.luma[P][LEVELS - 1], nullptr);
        g.ctx->CopyResource(g.diffRead, g.diff.t);
        D3D11_MAPPED_SUBRESOURCE dm;
        float changed = 1;
        if (SUCCEEDED(g.ctx->Map(g.diffRead, 0, D3D11_MAP_READ, 0, &dm))) {
            changed = *(const float*)dm.pData;
            g.ctx->Unmap(g.diffRead, 0);
        }
        if (changed == 0) {
            if (timing) { g.ctx->End(g.tq[qi][2]); g.ctx->End(g.tq[qi][0]); }
            g.repeats++;
            return true;
        }
    }
    Pass(g.soft[L], PS_LUMA_SOFT, &g.luma[L][0], nullptr, nullptr);

    // a new picture: how long since the last one, and is the blur keeping up?
    if (g.havePrev && g.lastPicture && shownAt > g.lastPicture) {
        double dt = Clamp((shownAt - g.lastPicture) / (double)g_freq.QuadPart, 1.0 / 500, 1.0 / 15);
        g.dtAvg += (dt - g.dtAvg) * 0.2;
    }
    g.lastPicture = shownAt;
    g_amountScale = (float)Clamp((1.0 / 120) / g.dtAvg, 0.3, 2.0);
    // late: 0 = the blur is ready well before the game's next picture ... 1 = it comes a picture or more too late
    double late = Clamp((g.lagAvg + g.spanAvg - 0.5 * g.dtAvg) / (0.75 * g.dtAvg), 0.0, 1.0);
    double slow = Clamp((1.0 / g.dtAvg - 30.0) / 20.0, 0.0, 1.0);   // 0 at 30 FPS or less ... 1 at 50 FPS or more
    double keep = (1.0 - late * late * (3 - 2 * late)) * (slow * slow * (3 - 2 * slow));
    g_fade += ((float)keep - g_fade) * 0.15f;
    g_fadeReason = g_fade > 0.9f ? 0 : slow < 1.0 ? 1 : 2;
    // the GPU takes long for the blur: fewer samples along each trail (with some margin, so it does not flip back and forth)
    if (g.spanAvg > 0.3 * g.dtAvg) g_maxSamples = 12;
    else if (g.spanAvg < 0.15 * g.dtAvg) g_maxSamples = 24;

    ID3D11Texture2D* back = nullptr;
    if (FAILED(g.swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return false;
    ID3D11RenderTargetView* rtv = nullptr;
    g.dev->CreateRenderTargetView(back, nullptr, &rtv);
    if (!rtv) { back->Release(); return false; }
    if (g.havePrev) {
        // motion, coarse to fine; then cleaned, smoothed, steadied over time and spread past edges
        Tex* last = &g.fin[1 - g.finIdx];
        // the camera's overall motion first: it guides the search, so repetitive textures do not tear into blocks
        Pass(g.glob, PS_GLOBAL, &g.soft[L], &g.soft[P], nullptr);
        Pass(g.gmv[g.finIdx], PS_GLOBAL_PICK, &g.glob, &g.gmv[1 - g.finIdx], nullptr);
        Pass(g.gfit, PS_GLOBAL_FIT, &g.gmv[g.finIdx], nullptr, nullptr);
        Pass(g.motion[LEVELS - 1], PS_COARSE, &g.luma[L][LEVELS - 1], &g.luma[P][LEVELS - 1], &g.gfit, last,
             (float)(1 << (LEVELS - 1)));
        for (int l = LEVELS - 2; l >= 1; l--)
            Pass(g.motion[l], PS_REFINE, &g.luma[L][l], &g.luma[P][l], &g.motion[l + 1], last, (float)(1 << l));
        Pass(g.motion[0], PS_FINE, &g.luma[L][0], &g.luma[P][0], &g.motion[1], last, 1);
        Pass(g.med, PS_MEDIAN, &g.motion[0], nullptr, nullptr);
        Pass(g.smooth, PS_SMOOTH, &g.med, nullptr, nullptr);
        Pass(g.fin[g.finIdx], PS_STEADY, &g.smooth, last, nullptr);
        Pass(g.dil, PS_DILATE, &g.fin[g.finIdx], nullptr, nullptr);
        g.finIdx = 1 - g.finIdx;
        Pass(rtv, g.w, g.h, PS_COMPOSITE, g.cur.srv, g.prev.srv, g.dil.srv, g.w, g.h);
        if (g_debugDump) DebugProbe(back);
    } else {
        float clear[4] = {0, 0, 0, 0};
        g.ctx->ClearRenderTargetView(rtv, clear);
    }
    if (timing) { g.ctx->End(g.tq[qi][2]); g.ctx->End(g.tq[qi][0]); }
    rtv->Release();
    back->Release();
    HRESULT ph = g.swap->Present(0, 0);
    if (FAILED(ph)) { Log("Present failed 0x%08lx", (unsigned long)ph); return false; }
    LARGE_INTEGER handed;
    QueryPerformanceCounter(&handed);
    if (shownAt > 0 && handed.QuadPart > shownAt)
        g.lagAvg += (Clamp((handed.QuadPart - shownAt) / (double)g_freq.QuadPart, 0.0, 0.2) - g.lagAvg) * 0.2;

    ID3D11ShaderResourceView* none[4] = {};
    g.ctx->PSSetShaderResources(0, 4, none);
    g.ctx->CopyResource(g.prev.t, g.cur.t);
    g.lumaIdx = P;
    g.havePrev = true;

    static int frames;
    static LONGLONG since;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    frames++;
    if (!since) since = now.QuadPart;
    if (now.QuadPart - since > g_freq.QuadPart * 10) {
        double secs = (now.QuadPart - since) / (double)g_freq.QuadPart;
        Log("running: %.0f frames per second (%.0f repeated pictures skipped), GPU %.2f ms per frame, game %.0f FPS, "
            "trail x%.2f, blur shown %.0f%%, delay %.1f ms, samples %d", frames / secs, g.repeats / secs,
            g.gpuN ? g.gpuMs / g.gpuN : 0.0, 1.0 / g.dtAvg, g_amountScale, g_fade * 100.0, g.lagAvg * 1000.0,
            g_maxSamples);
        frames = 0;
        since = now.QuadPart;
        g.repeats = 0;
        g.gpuMs = 0;
        g.gpuN = 0;
    }
    return true;
}

// ---------------------------------------------------------------- Roblox optimizer

// Only flags on Roblox's allowlist (anything else is ignored by the client, and could look like tampering).
// Values per profile: maximum quality, balanced, performance. nullptr = keep what was there before SecretBlox.
struct FlagDef { const char* key; const char* val[3]; };
// "Max quality" sharpens the textures but leaves the costly things (forced MSAA, long detail distances) to the game,
// so it never lowers the frame rate.
static const FlagDef kFlags[] = {
    {"DFFlagTextureQualityOverrideEnabled", {"True", "True", "True"}},
    {"DFIntTextureQualityOverride", {"3", "2", "1"}},
    {"FIntDebugForceMSAASamples", {nullptr, "1", "1"}},
    {"DFIntCSGLevelOfDetailSwitchingDistance", {nullptr, "2000", "100"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL12", {nullptr, "1000", "75"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL23", {nullptr, "1500", "100"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL34", {nullptr, "2500", "150"}},
    {"FIntGrassMovementReducedMotionFactor", {nullptr, "50", "0"}},
    {"FIntFRMMinGrassDistance", {nullptr, nullptr, "0"}},
    {"FIntFRMMaxGrassDistance", {nullptr, nullptr, "0"}},
    {"DFFlagDebugPauseVoxelizer", {nullptr, nullptr, "True"}},
};
// flags only the "More options" window sets (also SecretBlox's, so they are put back when it is undone)
static const char* kExtraKeys[] = {"FFlagDebugGraphicsPreferD3D11", "FFlagDebugGraphicsPreferVulkan",
                                   "FFlagDebugGraphicsPreferOpenGL", "DFIntDebugFRMQualityLevelOverride",
                                   "FFlagDebugSkyGray", "DFFlagDisableDPIScale"};
typedef std::vector<std::pair<std::string, std::string>> Wanted;   // flag -> value; a flag not listed keeps its own
static void Want(Wanted& w, const char* k, const char* v) {   // v nullptr: not SecretBlox's business after all
    for (size_t i = 0; i < w.size(); i++)
        if (w[i].first == k) {
            if (v) w[i].second = v;
            else w.erase(w.begin() + i);
            return;
        }
    if (v) w.push_back({k, v});
}
// What SecretBlox wants in the flag files: the profile's flags (1-3; 4 = none), then the "More options" choices.
static Wanted WantedFlags(int prof) {
    Wanted w;
    if (prof >= 1 && prof <= 3)
        for (auto& d : kFlags)
            if (d.val[prof - 1]) Want(w, d.key, d.val[prof - 1]);
    const Advanced& a = g_adv;
    if (a.renderer == 1) Want(w, "FFlagDebugGraphicsPreferD3D11", "True");
    if (a.renderer == 2) Want(w, "FFlagDebugGraphicsPreferVulkan", "True");
    if (a.renderer == 3) Want(w, "FFlagDebugGraphicsPreferOpenGL", "True");
    static const char* detail[5] = {nullptr, "3", "8", "14", "21"};
    if (a.detail) Want(w, "DFIntDebugFRMQualityLevelOverride", detail[a.detail]);
    static const char* tex[5] = {nullptr, "0", "1", "2", "3"};
    if (a.textures) {
        Want(w, "DFFlagTextureQualityOverrideEnabled", "True");
        Want(w, "DFIntTextureQualityOverride", tex[a.textures]);
    }
    static const char* msaa[4] = {nullptr, "1", "2", "4"};
    if (a.msaa) Want(w, "FIntDebugForceMSAASamples", msaa[a.msaa]);
    if (a.grass) {   // 1: the game's own grass (the profile's grass flags are dropped)
        Want(w, "FIntGrassMovementReducedMotionFactor", a.grass >= 2 ? "0" : nullptr);
        Want(w, "FIntFRMMinGrassDistance", a.grass == 3 ? "0" : nullptr);
        Want(w, "FIntFRMMaxGrassDistance", a.grass == 3 ? "0" : nullptr);
    }
    if (a.lod) {
        static const char* lod[4][4] = {{}, {"100", "75", "100", "150"}, {"500", "250", "500", "750"},
                                        {"1000", "1000", "1000", "1000"}};
        Want(w, "DFIntCSGLevelOfDetailSwitchingDistance", lod[a.lod][0]);
        Want(w, "DFIntCSGLevelOfDetailSwitchingDistanceL12", lod[a.lod][1]);
        Want(w, "DFIntCSGLevelOfDetailSwitchingDistanceL23", lod[a.lod][2]);
        Want(w, "DFIntCSGLevelOfDetailSwitchingDistanceL34", lod[a.lod][3]);
    }
    if (a.voxel) Want(w, "DFFlagDebugPauseVoxelizer", "True");
    if (a.sky) Want(w, "FFlagDebugSkyGray", "True");
    if (a.dpi) Want(w, "DFFlagDisableDPIScale", "True");
    return w;
}
static const int kQuality[3] = {10, 7, 4};   // Roblox's graphics quality slider (1-10) per profile
static const int kFpsCap = 240;              // the highest frame rate limit Roblox offers
static const WCHAR* ProfileName(int p) {
    static const WCHAR* it[5] = {L"Automatico", L"Qualità massima", L"Bilanciato", L"Prestazioni massime", L"Non modificare Roblox"};
    static const WCHAR* en[5] = {L"Automatic", L"Max quality", L"Balanced", L"Max performance", L"Leave Roblox alone"};
    return (g_it ? it : en)[p < 0 || p > 4 ? 0 : p];
}

// ---- the PC ----
struct Hardware {
    WCHAR gpu[128] = L"?";
    double vramGB = 0, ramGB = 0;
    bool integrated = false;
    int tier = 2;   // the profile that fits: 1 max quality, 2 balanced, 3 performance
};
static Hardware g_hw;

static void DetectHardware() {
    IDXGIFactory1* f = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&f))) {
        IDXGIAdapter1* a = nullptr;
        SIZE_T best = 0;
        bool any = false;
        for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; i++) {
            DXGI_ADAPTER_DESC1 d;
            if (SUCCEEDED(a->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && d.VendorId != 0x1414 &&
                (!any || d.DedicatedVideoMemory > best)) {
                any = true;
                best = d.DedicatedVideoMemory;
                wcscpy_s(g_hw.gpu, d.Description);
                g_hw.vramGB = d.DedicatedVideoMemory / 1073741824.0;
                // integrated graphics report little or no memory of their own (Intel Arc cards report plenty)
                g_hw.integrated = d.DedicatedVideoMemory < (SIZE_T)1536 * 1048576;
            }
            a->Release();
        }
        f->Release();
    }
    MEMORYSTATUSEX ms = {sizeof(ms)};
    GlobalMemoryStatusEx(&ms);
    g_hw.ramGB = ms.ullTotalPhys / 1073741824.0;
    if (g_hw.integrated || g_hw.vramGB < 3.0 || g_hw.ramGB < 6.0) g_hw.tier = 3;
    else if (g_hw.vramGB >= 5.5 && g_hw.ramGB >= 11.0) g_hw.tier = 1;
    else g_hw.tier = 2;
    Log("hardware: %ls, %.1f GB VRAM, %.1f GB RAM, integrated %d -> profile %d", g_hw.gpu, g_hw.vramGB, g_hw.ramGB,
        (int)g_hw.integrated, g_hw.tier);
}

static int EffectiveProfile() { return g_profile == 0 ? g_hw.tier : g_profile; }   // 1-3, or 4 = leave alone

// ---- files ----
static bool ReadAll(const std::wstring& path, std::string& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    out.assign(size, 0);
    bool ok = size == 0 || (ReadFile(f, &out[0], size, &got, nullptr) && got == size);
    CloseHandle(f);
    if (ok && out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF)
        out.erase(0, 3);
    return ok;
}

// Written to a temporary file first and then swapped in, so a file is never left half written.
static bool WriteAll(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".secretblox.tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    bool ok = WriteFile(f, data.data(), (DWORD)data.size(), &w, nullptr) && w == data.size();
    CloseHandle(f);
    if (ok) ok = MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(tmp.c_str());
    return ok;
}

static bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static void MakeDirs(std::wstring dir) {
    for (size_t i = 3; i < dir.size(); i++)
        if (dir[i] == L'\\') CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
}

// ---- a flat JSON object, as ClientAppSettings.json is: {"Name": value, ...}; values are kept as written ----
typedef std::vector<std::pair<std::string, std::string>> Flags;

static bool ParseFlags(const std::string& s, Flags& out) {
    out.clear();
    size_t i = 0, n = s.size();
    auto ws = [&] { while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++; };
    auto str = [&](std::string& v) {   // a string with its escapes kept as written, without the quotes
        if (i >= n || s[i] != '"') return false;
        size_t start = ++i;
        while (i < n && s[i] != '"') i += s[i] == '\\' ? 2 : 1;
        if (i >= n) return false;
        v = s.substr(start, i - start);
        i++;
        return true;
    };
    ws();
    if (i == n) return true;   // empty file: no flags
    if (s[i++] != '{') return false;
    for (;;) {
        ws();
        if (i < n && s[i] == '}') return true;
        std::string k, v;
        if (!str(k)) return false;
        ws();
        if (i >= n || s[i++] != ':') return false;
        ws();
        size_t start = i;
        if (i < n && s[i] == '"') {
            std::string inner;
            if (!str(inner)) return false;
        } else if (i < n && (s[i] == '{' || s[i] == '[')) {   // nested (not expected, kept as it is)
            int depth = 0;
            while (i < n) {
                if (s[i] == '"') { std::string t; if (!str(t)) return false; continue; }
                if (s[i] == '{' || s[i] == '[') depth++;
                if (s[i] == '}' || s[i] == ']') { if (--depth == 0) { i++; break; } }
                i++;
            }
        } else {
            while (i < n && s[i] != ',' && s[i] != '}' && s[i] != ' ' && s[i] != '\r' && s[i] != '\n' && s[i] != '\t') i++;
        }
        v = s.substr(start, i - start);
        if (v.empty()) return false;
        out.push_back({k, v});
        ws();
        if (i < n && s[i] == ',') { i++; continue; }
        if (i < n && s[i] == '}') return true;
        return false;
    }
}

static std::string WriteFlags(const Flags& f) {
    std::string o = "{\r\n";
    for (size_t i = 0; i < f.size(); i++) o += "  \"" + f[i].first + "\": " + f[i].second + (i + 1 < f.size() ? ",\r\n" : "\r\n");
    return o + "}\r\n";
}

static const std::string* FindFlag(const Flags& f, const char* k) {
    for (auto& p : f)
        if (p.first == k) return &p.second;
    return nullptr;
}

static void SetFlag(Flags& f, const char* k, const std::string* v) {   // nullptr removes it
    for (size_t i = 0; i < f.size(); i++)
        if (f[i].first == k) {
            if (v) f[i].second = *v;
            else f.erase(f.begin() + i);
            return;
        }
    if (v) f.push_back({k, *v});
}

static const char kNoOriginal[] = "SECRETBLOX: this file did not exist";

// Applies a profile (1-3, or 4 = only the "More options" choices) to one ClientAppSettings.json, or puts the original
// values back (0). Flags that are not SecretBlox's are never touched.
static bool ApplyFlagsTo(const std::wstring& path, int prof) {
    std::wstring bak = path + L".secretblox.bak";
    std::string cur;
    bool exists = ReadAll(path, cur);
    if (!Exists(bak)) {
        if (!prof) return true;   // never changed: nothing to put back
        size_t slash = path.rfind(L'\\');
        MakeDirs(path.substr(0, slash));
        if (!WriteAll(bak, exists ? cur : std::string(kNoOriginal))) return false;
    }
    std::string orig;
    ReadAll(bak, orig);
    bool hadOrig = orig != kNoOriginal;
    Flags of, f;
    if (hadOrig && !ParseFlags(orig, of)) of.clear();
    if (exists && !ParseFlags(cur, f)) {
        Log("optimizer: %ls is not a flag list I can read, left alone", path.c_str());
        return false;
    }
    Wanted want = prof ? WantedFlags(prof) : Wanted();
    std::vector<const char*> keys;
    for (auto& d : kFlags) keys.push_back(d.key);
    for (auto k : kExtraKeys) keys.push_back(k);
    for (auto k : keys) {
        const std::string* v = nullptr;
        for (auto& x : want)
            if (x.first == k) v = &x.second;
        if (v) {
            std::string q = "\"" + *v + "\"";
            SetFlag(f, k, &q);
        } else {
            SetFlag(f, k, FindFlag(of, k));   // the value from before SecretBlox, or none
        }
    }
    bool ok;
    if (!prof && !hadOrig && f.empty()) ok = !exists || DeleteFileW(path.c_str());
    else ok = WriteAll(path, WriteFlags(f));
    if (ok && !prof) DeleteFileW(bak.c_str());
    Log("optimizer: %ls %ls", prof ? L"flags written to" : L"flags restored in", path.c_str());
    return ok;
}

static std::wstring Env(const WCHAR* name) {
    WCHAR b[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(name, b, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(b) : std::wstring();
}

// Where FastFlags go: each bootstrapper's own file (it copies it into Roblox at every launch, so writing into Roblox's
// folder would be undone), and the plain Roblox player's version folders. names: what was found, for the window.
static std::vector<std::wstring> FlagFiles(std::wstring* names) {
    std::vector<std::wstring> out;
    std::wstring app = Env(L"APPDATA"), local = Env(L"LOCALAPPDATA");
    struct { std::wstring dir; const WCHAR* name; } boots[] = {
        {app + L"\\Froststrap", L"Froststrap"}, {local + L"\\Froststrap", L"Froststrap"},
        {local + L"\\Bloxstrap", L"Bloxstrap"}, {local + L"\\Fishstrap", L"Fishstrap"},
        {local + L"\\Voidstrap", L"Voidstrap"},
    };
    for (auto& b : boots) {
        if (!Exists(b.dir + L"\\Modifications") && !Exists(b.dir + L"\\Settings.json")) continue;
        out.push_back(b.dir + L"\\Modifications\\ClientSettings\\ClientAppSettings.json");
        if (names && names->find(b.name) == std::wstring::npos) *names += std::wstring(names->empty() ? L"" : L", ") + b.name;
    }
    bool plain = false;
    WIN32_FIND_DATAW fd;
    std::wstring vers = local + L"\\Roblox\\Versions\\";
    HANDLE h = FindFirstFileW((vers + L"version-*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring dir = vers + fd.cFileName;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Exists(dir + L"\\RobloxPlayerBeta.exe")) {
                out.push_back(dir + L"\\ClientSettings\\ClientAppSettings.json");
                plain = true;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (plain && names) *names += std::wstring(names->empty() ? L"" : L", ") + L"Roblox";
    return out;
}

static void ApplyFlagsAll(int prof) {
    for (auto& p : FlagFiles(nullptr)) ApplyFlagsTo(p, prof);
}

// ---- Roblox's own settings: graphics quality and frame rate limit (only while Roblox is closed: it rewrites the file
// when it exits) ----
static std::wstring GbsPath() { return Env(L"LOCALAPPDATA") + L"\\Roblox\\GlobalBasicSettings_13.xml"; }

static bool GetXmlValue(const std::string& x, const char* name, std::string& v) {
    std::string key = std::string("name=\"") + name + "\">";
    size_t a = x.find(key);
    if (a == std::string::npos) return false;
    a += key.size();
    size_t b = x.find('<', a);
    if (b == std::string::npos) return false;
    v = x.substr(a, b - a);
    return true;
}

static bool SetXmlValue(std::string& x, const char* name, const std::string& v) {
    std::string key = std::string("name=\"") + name + "\">";
    size_t a = x.find(key);
    if (a == std::string::npos) return false;
    a += key.size();
    size_t b = x.find('<', a);
    if (b == std::string::npos) return false;
    x.replace(a, b - a, v);
    return true;
}

static bool RobloxRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe = {sizeof(pe)};
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
        found = !_wcsicmp(pe.szExeFile, L"RobloxPlayerBeta.exe");
    CloseHandle(snap);
    return found;
}

static const char* kGbsKeys[] = {"SavedQualityLevel", "GraphicsQualityLevel", "FramerateCap"};

static bool ApplyGbs(int prof) {   // 1-3, or 0 = original values back
    std::wstring path = GbsPath(), bak = path + L".secretblox.bak";
    std::string x;
    if (!ReadAll(path, x)) return true;   // Roblox has not made it yet: its defaults stay
    if (!prof) {
        std::string orig, v;
        if (!ReadAll(bak, orig)) return true;
        for (auto k : kGbsKeys)
            if (GetXmlValue(orig, k, v)) SetXmlValue(x, k, v);
        bool ok = WriteAll(path, x);
        if (ok) DeleteFileW(bak.c_str());
        Log("optimizer: Roblox quality and frame rate restored");
        return ok;
    }
    if (!Exists(bak) && !WriteAll(bak, x)) return false;
    int q = kQuality[prof - 1];
    SetXmlValue(x, "SavedQualityLevel", std::to_string(q));
    SetXmlValue(x, "GraphicsQualityLevel", std::to_string(q * 2 + 1));   // Roblox's own scale: 10 -> 21
    static const int fpsChoice[5] = {0, 60, 120, 144, 240};
    if (g_adv.fps) {   // chosen in "More options"
        SetXmlValue(x, "FramerateCap", std::to_string(fpsChoice[g_adv.fps]));
        Log("optimizer: Roblox quality %d, frame rate limit %d (chosen)", q, fpsChoice[g_adv.fps]);
        return WriteAll(path, x);
    }
    std::string cap;   // raised to 240 when lower; "no limit" (0 or less) is left as it is
    int c = GetXmlValue(x, "FramerateCap", cap) ? atoi(cap.c_str()) : 0;
    if (c > 0 && c < kFpsCap) SetXmlValue(x, "FramerateCap", std::to_string(kFpsCap));
    Log("optimizer: Roblox quality %d, frame rate limit %d", q, kFpsCap);
    return WriteAll(path, x);
}

static void SetPending(bool on) {
    g_gbsPending = on;
    SaveInt(L"gbs_pending", on);
}

// Windows' own choice of graphics card for a program (Settings > Display > Graphics), for every Roblox SecretBlox finds:
// on laptops with two graphics cards Roblox otherwise often runs on the weak, built-in one. Only values SecretBlox set
// are removed again.
static const WCHAR kGpuPrefKey[] = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
static const WCHAR kGpuPrefHigh[] = L"GpuPreference=2;";
static std::vector<std::wstring> RobloxExes() {
    std::vector<std::wstring> out;
    std::wstring app = Env(L"APPDATA"), local = Env(L"LOCALAPPDATA");
    std::wstring roots[] = {local + L"\\Roblox\\Versions\\", app + L"\\Froststrap\\Versions\\",
                            local + L"\\Froststrap\\Versions\\", local + L"\\Bloxstrap\\Versions\\",
                            local + L"\\Fishstrap\\Versions\\", local + L"\\Voidstrap\\Versions\\"};
    for (auto& r : roots) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((r + L"version-*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            std::wstring exe = r + fd.cFileName + L"\\RobloxPlayerBeta.exe";
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Exists(exe)) out.push_back(exe);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return out;
}
static void ApplyGpuPreference(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kGpuPrefKey, 0, nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &k,
                        nullptr))
        return;
    bool weSet = IniInt(L"adv_gpu_set", 0) != 0;
    int n = 0;
    for (auto& exe : RobloxExes()) {
        WCHAR cur[64] = L"";
        DWORD size = sizeof(cur), type = 0;
        bool has = !RegQueryValueExW(k, exe.c_str(), nullptr, &type, (BYTE*)cur, &size) && type == REG_SZ;
        if (on && !has) {
            RegSetValueExW(k, exe.c_str(), 0, REG_SZ, (const BYTE*)kGpuPrefHigh, sizeof(kGpuPrefHigh));
            n++;
        } else if (!on && has && weSet && !wcscmp(cur, kGpuPrefHigh)) {
            RegDeleteValueW(k, exe.c_str());
            n++;
        }
    }
    RegCloseKey(k);
    if (on) SaveInt(L"adv_gpu_set", 1);
    else if (weSet) SaveInt(L"adv_gpu_set", 0);
    if (n) Log("optimizer: strongest graphics card for Roblox %s (%d)", on ? "chosen" : "no longer chosen", n);
}

// The flags for the chosen profile and options (also for Roblox versions that appeared since)
static void ApplyFlagsNow() {
    int prof = EffectiveProfile();
    ApplyFlagsAll(prof == 4 && !AdvAny() ? 0 : prof);
    ApplyGpuPreference(g_adv.gpu != 0);
}

// Writes what the chosen profile asks for: the flags now, Roblox's own settings now or when Roblox next closes.
static void ApplyProfile() {
    int prof = EffectiveProfile();
    ApplyFlagsNow();
    if (!RobloxRunning()) { ApplyGbs(prof == 4 ? 0 : prof); SetPending(false); }
    else SetPending(true);
}

static void RestoreAll() {
    ApplyFlagsAll(0);
    ApplyGpuPreference(false);
    if (!RobloxRunning()) { ApplyGbs(0); SetPending(false); }
    else SetPending(true);
}

// ---------------------------------------------------------------- updates
// Every 6 hours (and 20 s after start) SecretBlox reads version.txt, published on GitHub next to the downloads. When
// its build number is higher, the tray shows a message and the settings window an "Update" button: that downloads the
// new SecretBlox-Setup.exe, checks it against the SHA-256 in version.txt and runs it with /update (it installs without
// questions, keeps the earlier choices and starts SecretBlox again).
static const WCHAR kUpdHost[] = L"github.com";
static const WCHAR kUpdInfoPath[] = L"/SecretOfEternity/SecretBlox/releases/latest/download/version.txt";
static const WCHAR kUpdSetupPath[] = L"/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Setup.exe";
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#define WM_UPDATE (WM_APP + 8)   // wp: 1 a newer version exists, 2 its setup is downloaded, 3 the download failed
static volatile LONG g_updBusy;
static int g_updBuild;
static WCHAR g_updVersion[64];
static char g_updSha[65];
static WCHAR g_updFile[MAX_PATH];
static int g_updState;   // 0 nothing new, 1 a newer version exists, 2 downloading it, 3 the download failed

static bool HttpGet(const WCHAR* path, std::string& out, size_t maxBytes) {
    out.clear();
    HINTERNET ses = WinHttpOpen(L"SecretBlox", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses)   // Windows before 8.1
        ses = WinHttpOpen(L"SecretBlox", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return false;
    WinHttpSetTimeouts(ses, 10000, 10000, 15000, 30000);
    bool ok = false;
    HINTERNET con = WinHttpConnect(ses, kUpdHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             WINHTTP_FLAG_SECURE)
                        : nullptr;
    // GitHub answers with a redirect to its download server (https to https: WinHTTP follows it)
    if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr)) {
        DWORD status = 0, sz = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            ok = true;
            for (;;) {
                char buf[16384];
                DWORD got = 0;
                if (!WinHttpReadData(req, buf, sizeof(buf), &got)) { ok = false; break; }
                if (!got) break;
                out.append(buf, got);
                if (out.size() > maxBytes) { ok = false; break; }
            }
        }
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return ok;
}

// version.txt: lines "build=19", "version=1.9 alpha", "setup_sha256=<64 hex digits>"
static bool ParseVersionInfo(const std::string& t, int& build, std::wstring& ver, std::string& sha) {
    build = 0;
    size_t p = 0;
    while (p < t.size()) {
        size_t e = t.find('\n', p);
        if (e == std::string::npos) e = t.size();
        std::string line = t.substr(p, e - p);
        p = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "build") build = atoi(v.c_str());
        else if (k == "version") {
            WCHAR w[64] = L"";
            MultiByteToWideChar(CP_UTF8, 0, v.c_str(), -1, w, 63);
            ver = w;
        } else if (k == "setup_sha256") sha = v;
    }
    return build > 0 && !ver.empty();
}

static DWORD WINAPI UpdateCheckThread(LPVOID) {
    std::string t, sha;
    std::wstring ver;
    int build = 0;
    if (HttpGet(kUpdInfoPath, t, 4096) && ParseVersionInfo(t, build, ver, sha)) {
        Log("update check: published build %d (%ls), this is %d", build, ver.c_str(), SB_BUILD);
        if ((build > SB_BUILD || (g_updForce && build == SB_BUILD)) && sha.size() == 64) {
            g_updBuild = build;
            wcsncpy_s(g_updVersion, ver.c_str(), _TRUNCATE);
            strncpy_s(g_updSha, sha.c_str(), _TRUNCATE);
            PostMessageW(g_overlay, WM_UPDATE, 1, 0);
        }
    } else {
        Log("update check: no answer (offline?)");
    }
    InterlockedExchange(&g_updBusy, 0);
    return 0;
}

static void CheckForUpdate() {
    if (InterlockedCompareExchange(&g_updBusy, 1, 0)) return;
    HANDLE t = CreateThread(nullptr, 0, UpdateCheckThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    else InterlockedExchange(&g_updBusy, 0);
}

static bool Sha256Hex(const std::string& data, char out[65]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hh = nullptr;
    unsigned char d[32];
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptCreateHash(alg, &hh, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hh, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 && BCryptFinishHash(hh, d, 32, 0) == 0;
    if (hh) BCryptDestroyHash(hh);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    for (int i = 0; ok && i < 32; i++) sprintf_s(out + i * 2, 3, "%02x", d[i]);
    return ok;
}

static DWORD WINAPI UpdateDownloadThread(LPVOID) {
    std::string data;
    char sha[65] = "";
    bool ok = HttpGet(kUpdSetupPath, data, 64 << 20) && data.size() > 100000 && Sha256Hex(data, sha) &&
              !_stricmp(sha, g_updSha);
    if (ok) {
        WCHAR tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        swprintf_s(g_updFile, L"%sSecretBlox-Setup-%d.exe", tmp, g_updBuild);
        ok = WriteAll(g_updFile, data);
    }
    Log("update: download %s (%u bytes, sha256 %s)", ok ? "ok" : "FAILED", (unsigned)data.size(),
        sha[0] ? (_stricmp(sha, g_updSha) ? "different" : "matches") : "-");
    PostMessageW(g_overlay, WM_UPDATE, ok ? 2 : 3, 0);
    InterlockedExchange(&g_updBusy, 0);
    return 0;
}

static void StartUpdate() {
    if (!g_updBuild || InterlockedCompareExchange(&g_updBusy, 1, 0)) return;
    g_updState = 2;
    HANDLE t = CreateThread(nullptr, 0, UpdateDownloadThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    else { InterlockedExchange(&g_updBusy, 0); g_updState = 3; }
}

// ---------------------------------------------------------------- settings window

#define IDC_BLUR 101
#define IDC_AMOUNT 102
#define IDC_AMOUNT_TXT 103
#define IDC_PROFILE 104
#define IDC_APPLY 105
#define IDC_RESTORE 106
#define IDC_AUTOSTART 107
#define IDC_CLOSE 108
#define IDC_HW 109
#define IDC_STATUS 110
#define IDC_LANG 111
#define IDC_BLURSTATE 112
#define IDC_OPENLOG 113
#define IDC_MORE 114
#define IDC_UPDCHECK 115
#define IDC_UPDATE 116
#define IDC_VERSION 117
#define WM_REOPEN_SETTINGS (WM_APP + 7)

static HWND g_settings;
static HBITMAP g_bannerBmp;
static HFONT g_font, g_fontBold;
static SIZE g_settingsSize;   // the settings window's fixed outer size
static int g_dpi = 96;
static HINSTANCE g_inst;
static void UpdateTray();

static int Sc(int v) { return MulDiv(v, g_dpi, 96); }

static void UpdateStatus() {
    if (!g_settings) return;
    std::wstring found;
    FlagFiles(&found);
    WCHAR t[512];
    int prof = EffectiveProfile();
    const WCHAR* state = prof == 4 ? TR(L"Roblox non viene modificato.", L"Roblox is left alone.")
                       : g_gbsPending ? TR(L"Qualità grafica e limite FPS verranno scritti appena chiudi Roblox.",
                                           L"Graphics quality and FPS limit will be written as soon as you close Roblox.")
                                      : TR(L"Applicato.", L"Applied.");
    swprintf_s(t, TR(L"Trovati: %s\nProfilo in uso: %s. %s", L"Found: %s\nProfile in use: %s. %s"),
               found.empty() ? TR(L"nessun Roblox installato", L"no Roblox installed") : found.c_str(),
               prof == 4 ? ProfileName(4) : ProfileName(prof), state);
    SetDlgItemTextW(g_settings, IDC_STATUS, t);
}

static void UpdateBlurState() {
    if (!g_settings) return;
    WCHAR t[320];
    switch (g_blurState) {
        case BS_ACTIVE:
            if (g_fadeReason == 1)
                swprintf_s(t, TR(L"Stato: attivo su %s, ridotto: il gioco va sotto i 50 FPS",
                                 L"Status: active on %s, reduced: the game runs under 50 FPS"), g_gameName[0] ? g_gameName : L"Roblox");
            else if (g_fadeReason == 2)
                swprintf_s(t, TR(L"Stato: attivo su %s, ridotto: la scheda video non sta al passo",
                                 L"Status: active on %s, reduced: the graphics card cannot keep up"), g_gameName[0] ? g_gameName : L"Roblox");
            else swprintf_s(t, TR(L"Stato: attivo su %s", L"Status: active on %s"), g_gameName[0] ? g_gameName : L"Roblox");
            break;
        case BS_OFF: wcscpy_s(t, TR(L"Stato: spento (Ctrl+Alt+B per riaccenderlo)", L"Status: off (Ctrl+Alt+B turns it back on)")); break;
        case BS_NO_EXCLUDE:
            wcscpy_s(t, TR(L"Stato: non disponibile, serve Windows 10 versione 2004 o più recente",
                           L"Status: not available, needs Windows 10 version 2004 or newer"));
            break;
        case BS_FAILED:
            swprintf_s(t, TR(L"Stato: non parte: %s. Manda il diario a chi ti ha dato SecretBlox.",
                             L"Status: does not start: %s. Send the log to whoever gave you SecretBlox."), g_failText);
            break;
        default: wcscpy_s(t, TR(L"Stato: in attesa di Roblox (si accende quando Roblox è in primo piano)",
                                L"Status: waiting for Roblox (turns on when Roblox is in front)"));
    }
    WCHAR cur[320] = L"";
    GetDlgItemTextW(g_settings, IDC_BLURSTATE, cur, 320);
    if (wcscmp(cur, t)) SetDlgItemTextW(g_settings, IDC_BLURSTATE, t);
}

static void UpdateAmountText() {
    WCHAR t[16];
    swprintf_s(t, L"%d%%", g_amountPct);
    SetDlgItemTextW(g_settings, IDC_AMOUNT_TXT, t);
}

static HWND CtlIn(HWND parent, const WCHAR* cls, const WCHAR* text, DWORD style, int x, int y, int w, int h, int id,
                  bool bold = false) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, Sc(x), Sc(y), Sc(w), Sc(h), parent,
                             (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)(bold ? g_fontBold : g_font), TRUE);
    return c;
}
static HWND Ctl(const WCHAR* cls, const WCHAR* text, DWORD style, int x, int y, int w, int h, int id, bool bold = false) {
    return CtlIn(g_settings, cls, text, style, x, y, w, h, id, bold);
}

// The line at the bottom of the settings window: the version, or a newer one and its "Update" button.
static void UpdateVersionLine() {
    if (!g_settings) return;
    WCHAR t[160];
    const WCHAR* btn = nullptr;
    switch (g_updState) {
        case 1:
            swprintf_s(t, TR(L"Nuova versione: SecretBlox %s!", L"New version: SecretBlox %s!"), g_updVersion);
            btn = TR(L"Aggiorna", L"Update");
            break;
        case 2: swprintf_s(t, TR(L"Scarico SecretBlox %s...", L"Downloading SecretBlox %s..."), g_updVersion); break;
        case 3:
            wcscpy_s(t, TR(L"Aggiornamento non riuscito (internet?)", L"The update did not work (internet?)"));
            btn = TR(L"Riprova", L"Try again");
            break;
        default:
            swprintf_s(t, TR(L"SecretBlox %s  ·  resta attivo vicino all'orologio", L"SecretBlox %s  ·  stays active next to the clock"),
                       SB_VERSION);
    }
    SetDlgItemTextW(g_settings, IDC_VERSION, t);
    HWND b = GetDlgItem(g_settings, IDC_UPDATE);
    if (btn) SetWindowTextW(b, btn);
    ShowWindow(b, btn ? SW_SHOW : SW_HIDE);
}

static void ShowAdvanced();

static LRESULT CALLBACK SettingsProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        // The window has one size (its controls do not move): restoring it from the taskbar, snapping or a window tool
        // could stretch it and leave smears of the banner. Any change of size is turned back into the fixed one.
        case WM_GETMINMAXINFO:
            if (g_settingsSize.cx) {
                MINMAXINFO* mm = (MINMAXINFO*)lp;
                mm->ptMinTrackSize = mm->ptMaxTrackSize = mm->ptMaxSize = POINT{g_settingsSize.cx, g_settingsSize.cy};
                return 0;
            }
            break;
        case WM_WINDOWPOSCHANGING: {
            WINDOWPOS* pos = (WINDOWPOS*)lp;
            if (g_settingsSize.cx && !(pos->flags & SWP_NOSIZE) && pos->cx > 200 && pos->cy > 100 && pos->x > -30000) {
                pos->cx = g_settingsSize.cx;
                pos->cy = g_settingsSize.cy;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            if (g_bannerBmp) {
                BITMAP bm;
                GetObjectW(g_bannerBmp, sizeof(bm), &bm);
                HDC mem = CreateCompatibleDC(dc);
                HGDIOBJ old = SelectObject(mem, g_bannerBmp);
                SetStretchBltMode(dc, HALFTONE);
                int w = Sc(560), bh = MulDiv(w, bm.bmHeight, bm.bmWidth);   // the layout's width, whatever the window
                StretchBlt(dc, 0, 0, w, bh, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
                SelectObject(mem, old);
                DeleteDC(mem);
                // the title, in Comic Sans: a dark shadow, a purple outline, filled white to lavender
                HFONT tf = CreateFontW(-MulDiv(bh, 42, 100), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                       ANTIALIASED_QUALITY, 0, L"Comic Sans MS");
                HGDIOBJ oldFont = SelectObject(dc, tf);
                SetBkMode(dc, TRANSPARENT);
                SIZE ts;
                const WCHAR title[] = L"SecretBlox";
                GetTextExtentPoint32W(dc, title, 10, &ts);
                int tx = MulDiv(w, 162, 640), ty = (bh - ts.cy) / 2;
                SetTextColor(dc, RGB(18, 0, 36));
                TextOutW(dc, tx + Sc(2), ty + Sc(3), title, 10);
                HPEN pen = CreatePen(PS_SOLID, Sc(3), RGB(127, 0, 255));
                HGDIOBJ oldPen = SelectObject(dc, pen);
                BeginPath(dc);
                TextOutW(dc, tx, ty, title, 10);
                EndPath(dc);
                StrokePath(dc);
                BeginPath(dc);
                TextOutW(dc, tx, ty, title, 10);
                EndPath(dc);
                SelectClipPath(dc, RGN_COPY);
                TRIVERTEX v[2] = {{(LONG)tx, (LONG)ty, 0xFF00, 0xFF00, 0xFF00, 0},
                                  {(LONG)(tx + ts.cx), (LONG)(ty + ts.cy), 0xD800, 0xBC00, 0xFF00, 0}};
                GRADIENT_RECT gr = {0, 1};
                GradientFill(dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_V);
                SelectClipRgn(dc, nullptr);
                SelectObject(dc, oldPen);
                DeleteObject(pen);
                SelectObject(dc, oldFont);
                DeleteObject(tf);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        case WM_HSCROLL:
            if ((HWND)lp == GetDlgItem(h, IDC_AMOUNT)) {
                int v = (int)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0);
                g_amountPct = Clamp((v + 12) / 25 * 25, 25, 400);   // steps of 25 %
                SaveInt(L"blur_amount", g_amountPct);
                UpdateAmountText();
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_BLUR:
                    g_enabled = IsDlgButtonChecked(h, IDC_BLUR) == BST_CHECKED;
                    SaveEnabled();
                    UpdateTray();
                    break;
                case IDC_AUTOSTART:
                    g_autostart = IsDlgButtonChecked(h, IDC_AUTOSTART) == BST_CHECKED;
                    ApplyAutostart();
                    break;
                case IDC_OPENLOG: {
                    WCHAR lp[MAX_PATH];
                    swprintf_s(lp, L"%sSecretBlox.log", g_dir);
                    ShellExecuteW(h, L"open", L"notepad.exe", lp, nullptr, SW_SHOWNORMAL);
                    break;
                }
                case IDC_LANG:
                    if (HIWORD(wp) == CBN_SELCHANGE) {
                        int l = (int)SendDlgItemMessageW(h, IDC_LANG, CB_GETCURSEL, 0, 0);
                        g_language = Clamp(l, 0, 2);
                        SaveInt(L"language", g_language);
                        PickLanguage();
                        UpdateTray();
                        PostMessageW(g_overlay, WM_REOPEN_SETTINGS, 0, 0);   // rebuilt in the new language
                    }
                    break;
                case IDC_APPLY:
                    g_profile = (int)SendDlgItemMessageW(h, IDC_PROFILE, CB_GETCURSEL, 0, 0);
                    if (g_profile < 0) g_profile = 0;
                    SaveInt(L"profile", g_profile);
                    ApplyProfile();
                    UpdateStatus();
                    break;
                case IDC_RESTORE:
                    g_profile = 4;
                    SaveInt(L"profile", 4);
                    SendDlgItemMessageW(h, IDC_PROFILE, CB_SETCURSEL, 4, 0);
                    g_adv = Advanced();   // the "More options" choices go too (they are flags as well)
                    SaveAdvanced();
                    RestoreAll();
                    UpdateStatus();
                    break;
                case IDC_MORE:
                    ShowAdvanced();
                    break;
                case IDC_UPDCHECK:
                    g_updCheck = IsDlgButtonChecked(h, IDC_UPDCHECK) == BST_CHECKED;
                    SaveInt(L"update_check", g_updCheck);
                    if (g_updCheck) CheckForUpdate();
                    break;
                case IDC_UPDATE:
                    StartUpdate();
                    UpdateVersionLine();
                    break;
                case IDC_CLOSE:
                    DestroyWindow(h);
                    break;
            }
            return 0;
        case WM_TIMER:
            UpdateBlurState();
            return 0;
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            KillTimer(h, 1);
            g_settings = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void ShowSettings() {
    if (g_settings) {
        ShowWindow(g_settings, SW_RESTORE);
        SetForegroundWindow(g_settings);
        return;
    }
    g_dpi = GetDpiForSystem();
    if (!g_font) {
        g_font = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                             L"Comic Sans MS");
        g_fontBold = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 CLEARTYPE_QUALITY, 0, L"Comic Sans MS");
        g_bannerBmp = (HBITMAP)LoadImageW(g_inst, MAKEINTRESOURCEW(2), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    }
    const int W = 560, H = 692;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, Sc(W), Sc(H)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, g_dpi);
    g_settingsSize = SIZE{r.right - r.left, r.bottom - r.top};
    g_settings = CreateWindowExW(0, L"SecretBloxSettings", L"SecretBlox (alpha)", style, CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_inst, nullptr);
    if (!g_settings) return;
    int top = MulDiv(W, 150, 640) + 10;   // under the banner (scaled to the window's width)   // under the banner (640 x 150 picture)

    Ctl(L"BUTTON", L"Motion blur", BS_GROUPBOX, 12, top, 536, 134, 0, true);
    HWND cb = Ctl(L"BUTTON", TR(L"Motion blur su Roblox   (Ctrl+Alt+B per accenderlo e spegnerlo)",
                                L"Motion blur in Roblox   (Ctrl+Alt+B turns it on and off)"), BS_AUTOCHECKBOX | WS_TABSTOP,
                  28, top + 24, 510, 22, IDC_BLUR);
    SendMessageW(cb, BM_SETCHECK, g_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    Ctl(L"STATIC", TR(L"Lunghezza della scia", L"Trail length"), SS_LEFT, 28, top + 62, 150, 20, 0);
    HWND tb = Ctl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP, 180, top + 56, 290, 30, IDC_AMOUNT);
    SendMessageW(tb, TBM_SETRANGE, TRUE, MAKELPARAM(25, 400));
    SendMessageW(tb, TBM_SETTICFREQ, 25, 0);
    SendMessageW(tb, TBM_SETLINESIZE, 0, 25);
    SendMessageW(tb, TBM_SETPAGESIZE, 0, 50);
    SendMessageW(tb, TBM_SETPOS, TRUE, g_amountPct);
    Ctl(L"STATIC", L"", SS_LEFT, 478, top + 62, 64, 20, IDC_AMOUNT_TXT, true);
    UpdateAmountText();
    Ctl(L"STATIC", L"", SS_LEFT, 28, top + 94, 380, 34, IDC_BLURSTATE);
    Ctl(L"BUTTON", TR(L"Apri il diario", L"Open the log"), WS_TABSTOP, 420, top + 96, 112, 26, IDC_OPENLOG);
    UpdateBlurState();
    SetTimer(g_settings, 1, 1000, nullptr);

    int y2 = top + 146;
    Ctl(L"BUTTON", TR(L"Ottimizzazione Roblox  (compatibile con Froststrap, Bloxstrap, Fishstrap)",
                      L"Roblox optimization  (works with Froststrap, Bloxstrap, Fishstrap)"), BS_GROUPBOX, 12, y2, 536,
        258, 0, true);
    WCHAR hw[300];
    swprintf_s(hw, TR(L"Il tuo PC: %s, %.0f GB di memoria video, %.0f GB di RAM.\nProfilo consigliato: %s.",
                      L"Your PC: %s, %.0f GB video memory, %.0f GB RAM.\nRecommended profile: %s."), g_hw.gpu,
               g_hw.vramGB, g_hw.ramGB, ProfileName(g_hw.tier));
    Ctl(L"STATIC", hw, SS_LEFT, 28, y2 + 22, 504, 46, IDC_HW);
    Ctl(L"STATIC", TR(L"Profilo", L"Profile"), SS_LEFT, 28, y2 + 78, 60, 20, 0);
    HWND combo = Ctl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 92, y2 + 74, 280, 200, IDC_PROFILE);
    for (int i = 0; i < 5; i++) {
        WCHAR item[96];
        if (i == 0) swprintf_s(item, TR(L"Automatico (%s)", L"Automatic (%s)"), ProfileName(g_hw.tier));
        else wcscpy_s(item, ProfileName(i));
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)item);
    }
    SendMessageW(combo, CB_SETCURSEL, g_profile, 0);
    Ctl(L"BUTTON", TR(L"Applica", L"Apply"), BS_DEFPUSHBUTTON | WS_TABSTOP, 392, y2 + 73, 140, 28, IDC_APPLY);
    Ctl(L"STATIC",
        TR(L"Solo FastFlag permesse da Roblox: nessun rischio di ban. Le tue FastFlag restano dove sono. Limite FPS a 240. "
           L"Qualità massima non toglie FPS; sui PC deboli alza le FPS togliendo le cose pesanti (luci voxel, MSAA, erba).",
           L"Only FastFlags allowed by Roblox: no ban risk. Your own FastFlags stay as they are. FPS limit 240. "
           L"Max quality costs no FPS; on weak PCs it raises FPS by removing heavy things (voxel lighting, MSAA, grass)."),
        SS_LEFT, 28, y2 + 108, 504, 58, 0);
    Ctl(L"STATIC", L"", SS_LEFT, 28, y2 + 168, 504, 52, IDC_STATUS);
    Ctl(L"BUTTON", TR(L"Ripristina originali", L"Restore originals"), WS_TABSTOP, 28, y2 + 222, 170, 26, IDC_RESTORE);
    Ctl(L"BUTTON", TR(L"Altre opzioni...", L"More options..."), WS_TABSTOP, 210, y2 + 222, 170, 26, IDC_MORE);

    int y3 = y2 + 270;
    Ctl(L"BUTTON", TR(L"Generale", L"General"), BS_GROUPBOX, 12, y3, 536, 84, 0, true);
    HWND as = Ctl(L"BUTTON", TR(L"Avvia SecretBlox con Windows", L"Start SecretBlox with Windows"), BS_AUTOCHECKBOX | WS_TABSTOP,
                  28, y3 + 24, 260, 22, IDC_AUTOSTART);
    SendMessageW(as, BM_SETCHECK, g_autostart ? BST_CHECKED : BST_UNCHECKED, 0);
    Ctl(L"STATIC", TR(L"Lingua", L"Language"), SS_LEFT, 300, y3 + 27, 70, 20, 0);
    HWND lang = Ctl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 372, y3 + 22, 160, 120, IDC_LANG);
    SendMessageW(lang, CB_ADDSTRING, 0, (LPARAM)TR(L"Come Windows", L"Like Windows"));
    SendMessageW(lang, CB_ADDSTRING, 0, (LPARAM)L"Italiano");
    SendMessageW(lang, CB_ADDSTRING, 0, (LPARAM)L"English");
    SendMessageW(lang, CB_SETCURSEL, g_language, 0);
    HWND uc = Ctl(L"BUTTON", TR(L"Avvisami quando esce una nuova versione", L"Tell me when a new version comes out"),
                  BS_AUTOCHECKBOX | WS_TABSTOP, 28, y3 + 52, 400, 22, IDC_UPDCHECK);
    SendMessageW(uc, BM_SETCHECK, g_updCheck ? BST_CHECKED : BST_UNCHECKED, 0);
    Ctl(L"STATIC", L"", SS_LEFT, 12, y3 + 98, 310, 20, IDC_VERSION);
    Ctl(L"BUTTON", TR(L"Aggiorna", L"Update"), WS_TABSTOP, 330, y3 + 92, 110, 28, IDC_UPDATE, true);
    Ctl(L"BUTTON", TR(L"Chiudi", L"Close"), WS_TABSTOP, 448, y3 + 92, 100, 28, IDC_CLOSE);
    UpdateVersionLine();
    UpdateStatus();
    ShowWindow(g_settings, SW_SHOW);
    SetForegroundWindow(g_settings);
}

// ---------------------------------------------------------------- "More options" window

#define IDA_FIRST_COMBO 201   // 201..207: the choices below, in this order
#define IDA_VOXEL 211
#define IDA_SKY 212
#define IDA_DPI 213
#define IDA_GPU 214
#define IDA_AUTO 220
#define IDA_APPLY 221
#define IDA_CLOSE 222
#define IDA_STATUS 223
static HWND g_advWnd;
static SIZE g_advSize;

struct AdvRow { const WCHAR* it; const WCHAR* en; int count; const WCHAR* itemsIt[5]; const WCHAR* itemsEn[5]; };
static const AdvRow kAdvRows[7] = {
    {L"Motore grafico", L"Graphics engine", 4, {L"Automatico", L"DirectX 11", L"Vulkan", L"OpenGL"},
     {L"Automatic", L"DirectX 11", L"Vulkan", L"OpenGL"}},
    {L"Dettaglio grafico", L"Graphics detail", 5, {L"Automatico", L"Basso", L"Medio", L"Alto", L"Massimo"},
     {L"Automatic", L"Low", L"Medium", L"High", L"Highest"}},
    {L"Texture", L"Textures", 5, {L"Automatiche", L"Basse", L"Medie", L"Alte", L"Massime"},
     {L"Automatic", L"Low", L"Medium", L"High", L"Highest"}},
    {L"Anti-aliasing (MSAA)", L"Anti-aliasing (MSAA)", 4, {L"Automatico", L"Spento", L"2x", L"4x"},
     {L"Automatic", L"Off", L"2x", L"4x"}},
    {L"Erba", L"Grass", 4, {L"Automatica", L"Come nel gioco", L"Ferma", L"Niente erba"},
     {L"Automatic", L"As in the game", L"Still", L"No grass"}},
    {L"Distanza dei dettagli", L"Detail distance", 4, {L"Automatica", L"Vicina (più FPS)", L"Media", L"Lontana (più dettagli)"},
     {L"Automatic", L"Near (more FPS)", L"Medium", L"Far (more detail)"}},
    {L"Limite FPS", L"FPS limit", 5, {L"Automatico (240)", L"60", L"120", L"144", L"240"},
     {L"Automatic (240)", L"60", L"120", L"144", L"240"}},
};

static int* AdvValue(int row) {
    int* v[7] = {&g_adv.renderer, &g_adv.detail, &g_adv.textures, &g_adv.msaa, &g_adv.grass, &g_adv.lod, &g_adv.fps};
    return v[row];
}

static void FillAdvanced(HWND h) {
    for (int r = 0; r < 7; r++) SendDlgItemMessageW(h, IDA_FIRST_COMBO + r, CB_SETCURSEL, *AdvValue(r), 0);
    CheckDlgButton(h, IDA_VOXEL, g_adv.voxel ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDA_SKY, g_adv.sky ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDA_DPI, g_adv.dpi ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDA_GPU, g_adv.gpu ? BST_CHECKED : BST_UNCHECKED);
}

static LRESULT CALLBACK AdvancedProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_GETMINMAXINFO:   // one size, like the settings window
            if (g_advSize.cx) {
                MINMAXINFO* mm = (MINMAXINFO*)lp;
                mm->ptMinTrackSize = mm->ptMaxTrackSize = mm->ptMaxSize = POINT{g_advSize.cx, g_advSize.cy};
                return 0;
            }
            break;
        case WM_WINDOWPOSCHANGING: {
            WINDOWPOS* pos = (WINDOWPOS*)lp;
            if (g_advSize.cx && !(pos->flags & SWP_NOSIZE) && pos->cx > 200 && pos->cy > 100 && pos->x > -30000) {
                pos->cx = g_advSize.cx;
                pos->cy = g_advSize.cy;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDA_AUTO:
                    g_adv = Advanced();
                    FillAdvanced(h);
                    SetDlgItemTextW(h, IDA_STATUS, TR(L"Tutto su automatico: premi Applica.", L"All set to automatic: click Apply."));
                    break;
                case IDA_APPLY: {
                    for (int r = 0; r < 7; r++) {
                        int v = (int)SendDlgItemMessageW(h, IDA_FIRST_COMBO + r, CB_GETCURSEL, 0, 0);
                        *AdvValue(r) = v < 0 ? 0 : v;
                    }
                    g_adv.voxel = IsDlgButtonChecked(h, IDA_VOXEL) == BST_CHECKED;
                    g_adv.sky = IsDlgButtonChecked(h, IDA_SKY) == BST_CHECKED;
                    g_adv.dpi = IsDlgButtonChecked(h, IDA_DPI) == BST_CHECKED;
                    g_adv.gpu = IsDlgButtonChecked(h, IDA_GPU) == BST_CHECKED;
                    SaveAdvanced();
                    ApplyProfile();
                    UpdateStatus();
                    Log("options: renderer %d detail %d textures %d msaa %d grass %d lod %d fps %d voxel %d sky %d dpi %d gpu %d",
                        g_adv.renderer, g_adv.detail, g_adv.textures, g_adv.msaa, g_adv.grass, g_adv.lod, g_adv.fps,
                        g_adv.voxel, g_adv.sky, g_adv.dpi, g_adv.gpu);
                    SetDlgItemTextW(h, IDA_STATUS,
                                    RobloxRunning()
                                        ? TR(L"Fatto. Vale dalla prossima volta che apri Roblox (il limite FPS appena lo chiudi).",
                                             L"Done. It takes effect the next time you open Roblox (the FPS limit as soon as you close it).")
                                        : TR(L"Fatto. Vale dalla prossima volta che apri Roblox.",
                                             L"Done. It takes effect the next time you open Roblox."));
                    break;
                }
                case IDA_CLOSE:
                    DestroyWindow(h);
                    break;
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            g_advWnd = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void ShowAdvanced() {
    if (g_advWnd) {
        ShowWindow(g_advWnd, SW_RESTORE);
        SetForegroundWindow(g_advWnd);
        return;
    }
    const int W = 470, H = 520;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, Sc(W), Sc(H)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, g_dpi);
    g_advSize = SIZE{r.right - r.left, r.bottom - r.top};
    g_advWnd = CreateWindowExW(0, L"SecretBloxAdvanced", TR(L"SecretBlox: altre opzioni", L"SecretBlox: more options"), style,
                               CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, g_settings, nullptr,
                               g_inst, nullptr);
    if (!g_advWnd) return;
    HWND h = g_advWnd;
    CtlIn(h, L"STATIC",
          TR(L"Solo FastFlag permesse da Roblox (nessun rischio di ban). \"Automatico\" lascia decidere al profilo. "
             L"Le scelte valgono dalla prossima volta che apri Roblox.",
             L"Only FastFlags allowed by Roblox (no ban risk). \"Automatic\" lets the profile decide. "
             L"Choices take effect the next time you open Roblox."),
          SS_LEFT, 16, 12, 438, 52, 0);
    for (int row = 0; row < 7; row++) {
        const AdvRow& a = kAdvRows[row];
        int y = 72 + row * 34;
        CtlIn(h, L"STATIC", TR(a.it, a.en), SS_LEFT, 16, y + 4, 180, 20, 0);
        HWND c = CtlIn(h, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 200, y, 254, 200, IDA_FIRST_COMBO + row);
        for (int i = 0; i < a.count; i++) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)TR(a.itemsIt[i], a.itemsEn[i]));
    }
    int y = 72 + 7 * 34 + 4;
    CtlIn(h, L"BUTTON", TR(L"Luce più semplice (luci voxel in pausa: più FPS)", L"Simpler lighting (voxel lighting paused: more FPS)"),
          BS_AUTOCHECKBOX | WS_TABSTOP, 16, y, 438, 22, IDA_VOXEL);
    CtlIn(h, L"BUTTON", TR(L"Cielo grigio semplice (più FPS sui PC deboli)", L"Plain grey sky (more FPS on weak PCs)"),
          BS_AUTOCHECKBOX | WS_TABSTOP, 16, y + 26, 438, 22, IDA_SKY);
    CtlIn(h, L"BUTTON", TR(L"Interfaccia nitida sugli schermi con zoom (niente scala DPI)",
                           L"Sharp interface on zoomed screens (no DPI scaling)"),
          BS_AUTOCHECKBOX | WS_TABSTOP, 16, y + 52, 438, 22, IDA_DPI);
    CtlIn(h, L"BUTTON", TR(L"Roblox sulla scheda video più potente (portatili con due schede)",
                           L"Roblox on the strongest graphics card (laptops with two)"),
          BS_AUTOCHECKBOX | WS_TABSTOP, 16, y + 78, 438, 22, IDA_GPU);
    CtlIn(h, L"STATIC", L"", SS_LEFT, 16, y + 110, 438, 36, IDA_STATUS);
    CtlIn(h, L"BUTTON", TR(L"Tutto automatico", L"All automatic"), WS_TABSTOP, 16, H - 44, 150, 28, IDA_AUTO);
    CtlIn(h, L"BUTTON", TR(L"Applica", L"Apply"), BS_DEFPUSHBUTTON | WS_TABSTOP, 246, H - 44, 100, 28, IDA_APPLY);
    CtlIn(h, L"BUTTON", TR(L"Chiudi", L"Close"), WS_TABSTOP, 354, H - 44, 100, 28, IDA_CLOSE);
    FillAdvanced(h);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
}

// ---------------------------------------------------------------- tray, main loop

#define WM_TRAY (WM_APP + 1)
#define ID_TOGGLE 1
#define ID_SETTINGS 2
#define ID_EXIT 3
static NOTIFYICONDATAW g_tray;
static bool g_quit;
static UINT g_taskbarCreated;

static void UpdateTray() {
    swprintf_s(g_tray.szTip, L"SecretBlox alpha: motion blur %s", g_enabled ? TR(L"attivo", L"on") : TR(L"spento", L"off"));
    Shell_NotifyIconW(NIM_MODIFY, &g_tray);
    if (g_settings) CheckDlgButton(g_settings, IDC_BLUR, g_enabled ? BST_CHECKED : BST_UNCHECKED);
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreated && msg) {   // Explorer restarted: the tray icon is gone, put it back
        Shell_NotifyIconW(NIM_ADD, &g_tray);
        return 0;
    }
    switch (msg) {
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_CLOSE:   // the installer / uninstaller asks it to quit
            g_quit = true;
            return 0;
        case WM_HOTKEY:
            g_enabled = !g_enabled;
            SaveEnabled();
            UpdateTray();
            return 0;
        case WM_UPDATE:
            if (wp == 1) {   // a newer version: tell once per version, keep the button in the settings window
                if (g_updState != 2) g_updState = 1;
                if (IniInt(L"update_seen", 0) != g_updBuild) {
                    SaveInt(L"update_seen", g_updBuild);
                    g_tray.uFlags |= NIF_INFO;
                    g_tray.dwInfoFlags = NIIF_INFO;
                    swprintf_s(g_tray.szInfoTitle, TR(L"SecretBlox %s è uscito", L"SecretBlox %s is out"), g_updVersion);
                    wcscpy_s(g_tray.szInfo, TR(L"Clicca qui, poi \"Aggiorna\": si installa da solo.",
                                               L"Click here, then \"Update\": it installs by itself."));
                    Shell_NotifyIconW(NIM_MODIFY, &g_tray);
                    g_tray.uFlags &= ~NIF_INFO;
                }
            } else if (wp == 2) {   // downloaded and checked: the setup closes this SecretBlox and starts the new one
                Log("update: starting %ls /update", g_updFile);
                if ((INT_PTR)ShellExecuteW(nullptr, L"open", g_updFile, L"/update", nullptr, SW_SHOWNORMAL) <= 32)
                    g_updState = 3;
            } else {
                g_updState = 3;
            }
            UpdateVersionLine();
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == NIN_BALLOONUSERCLICK) {
                ShowSettings();
            } else if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) {
                ShowSettings();
            } else if (LOWORD(lp) == WM_RBUTTONUP) {
                HMENU m = CreatePopupMenu();
                AppendMenuW(m, MF_STRING, ID_SETTINGS, TR(L"Apri SecretBlox", L"Open SecretBlox"));
                AppendMenuW(m, MF_STRING | (g_enabled ? MF_CHECKED : 0), ID_TOGGLE,
                            TR(L"Motion blur attivo\tCtrl+Alt+B", L"Motion blur on\tCtrl+Alt+B"));
                AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(m, MF_STRING, ID_EXIT, TR(L"Esci", L"Quit"));
                SetMenuDefaultItem(m, ID_SETTINGS, FALSE);
                POINT pt;
                GetCursorPos(&pt);
                SetForegroundWindow(h);
                int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
                DestroyMenu(m);
                if (cmd == ID_TOGGLE) { g_enabled = !g_enabled; SaveEnabled(); UpdateTray(); }
                if (cmd == ID_SETTINGS) ShowSettings();
                if (cmd == ID_EXIT) g_quit = true;
            }
            return 0;
        case WM_DISPLAYCHANGE:
            FreeGpu();   // set up again on the next frame
            return 0;
        case WM_REOPEN_SETTINGS:
            if (g_settings) DestroyWindow(g_settings);
            ShowSettings();
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// The earlier, separate GameMotionBlur program: quit it and stop it from starting with Windows (SecretBlox replaces it).
static void RetireGameMotionBlur() {
    if (HWND old = FindWindowW(L"GameMotionBlurOverlay", nullptr)) {
        PostThreadMessageW(GetWindowThreadProcessId(old, nullptr), WM_QUIT, 0, 0);
        Log("GameMotionBlur was running: asked it to quit");
    }
    HKEY k;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k)) {
        if (RegDeleteValueW(k, L"GameMotionBlur") == ERROR_SUCCESS) Log("GameMotionBlur no longer starts with Windows");
        RegCloseKey(k);
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR cmdLine, int) {
    g_inst = inst;
    WCHAR self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    wcscpy_s(g_dir, self);
    if (WCHAR* slash = wcsrchr(g_dir, L'\\')) slash[1] = 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    bool openSettings = wcsstr(cmdLine, L"/settings") != nullptr;

    // "/checkshaders": compiles every shader with this PC's d3dcompiler and writes the result to shaders-check.txt
    // next to the program (a test: no window, no capture)
    WCHAR selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    CharLowerW(selfPath);
    if (wcsstr(cmdLine, L"/checkshaders") || wcsstr(selfPath, L"checkshaders")) {   // (or a copy named so: no console)
        WCHAR out[MAX_PATH];
        swprintf_s(out, L"%lsshaders-check.txt", g_dir);
        FILE* f = _wfopen(out, L"w");
        if (!f) return 1;
        HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
        D3DCompile_t compile = m ? (D3DCompile_t)(void*)GetProcAddress(m, "D3DCompile") : nullptr;
        int bad = 0;
        if (!compile) { fprintf(f, "d3dcompiler_47.dll missing\n"); bad++; }
        for (int i = -1; compile && i < PS_COUNT; i++) {
            const char* entry = i < 0 ? "VS" : kPsNames[i];
            ID3DBlob *code = nullptr, *err = nullptr;
            HRESULT hr = compile(kShaders, sizeof(kShaders) - 1, "blur", nullptr, nullptr, entry, i < 0 ? "vs_5_0" : "ps_5_0",
                                 1 << 15, 0, &code, &err);
            fprintf(f, "%s: %s (%u bytes)\n", entry, SUCCEEDED(hr) ? "ok" : "FAILED", code ? (unsigned)code->GetBufferSize() : 0);
            if (err) fprintf(f, "%.*s\n", (int)err->GetBufferSize(), (const char*)err->GetBufferPointer());
            if (FAILED(hr)) bad++;
            Release(code);
            Release(err);
        }
        fprintf(f, bad ? "RESULT: %d FAILED\n" : "RESULT: ALL OK\n", bad);
        fclose(f);
        return bad ? 1 : 0;
    }

    // "/restore" (used by the uninstaller): Roblox's original settings back, then quit
    if (wcsstr(cmdLine, L"/restore")) {
        LoadSettings();
        RestoreAll();
        if (g_gbsPending)
            MessageBoxW(nullptr, TR(L"Le FastFlag originali sono state ripristinate. Qualità grafica e limite FPS di Roblox "
                                    L"non si possono ripristinare mentre Roblox è aperto: chiudilo e reimpostali dal menu di Roblox.",
                                    L"The original FastFlags have been restored. Roblox's graphics quality and FPS limit cannot be "
                                    L"restored while Roblox is open: close it and set them again from Roblox's menu."),
                        L"SecretBlox", MB_ICONINFORMATION);
        return 0;
    }

    // Another SecretBlox already running: show its window (or, if it is an older copy, take over from it)
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"SecretBlox_single");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND other = FindWindowW(L"SecretBloxOverlay", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other, WM_TRAY, 1, WM_LBUTTONUP);   // opens its settings window
            return 0;
        }
    }
    if (mutex && WaitForSingleObject(mutex, 5000) == WAIT_TIMEOUT) return 0;

    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    QueryPerformanceFrequency(&g_freq);
    LoadSettings();
    ApplyAutostart();
    Log("SecretBlox %ls (build %d) start: blur_amount=%d profile=%d first_run=%d", SB_VERSION, SB_BUILD, g_amountPct,
        g_profile, (int)g_firstRun);
    RetireGameMotionBlur();
    DetectHardware();

    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    HICON bigIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                      GetSystemMetrics(SM_CYICON), 0);
    HICON smallIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                        GetSystemMetrics(SM_CYSMICON), 0);
    WNDCLASSEXW sc = {sizeof(sc)};
    sc.lpfnWndProc = SettingsProc;
    sc.style = CS_HREDRAW | CS_VREDRAW;
    sc.hInstance = inst;
    sc.lpszClassName = L"SecretBloxSettings";
    sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    sc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    sc.hIcon = bigIcon;
    sc.hIconSm = smallIcon;
    RegisterClassExW(&sc);
    sc.lpfnWndProc = AdvancedProc;
    sc.lpszClassName = L"SecretBloxAdvanced";
    RegisterClassExW(&sc);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"SecretBloxOverlay";
    RegisterClassW(&wc);
    g_overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                    WS_EX_NOREDIRECTIONBITMAP,
                                wc.lpszClassName, L"SecretBlox", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!g_overlay) return 1;
    SetLayeredWindowAttributes(g_overlay, 0, 255, LWA_ALPHA);
    // Never part of a screen capture: the blur must not see (and blur) itself.
    bool canBlur = g_debugCapture || SetWindowDisplayAffinity(g_overlay, WDA_EXCLUDEFROMCAPTURE);
    if (!canBlur) Log("this Windows cannot exclude a window from capture: motion blur off, optimizer only");
    RegisterHotKey(g_overlay, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'B');
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_overlay;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY;
    g_tray.hIcon = smallIcon ? smallIcon : LoadIconW(nullptr, IDI_APPLICATION);
    Shell_NotifyIconW(NIM_ADD, &g_tray);
    UpdateTray();

    // first start: the profile that fits this PC, right away
    if (g_firstRun) { ApplyProfile(); openSettings = true; }
    else ApplyFlagsNow();   // new Roblox versions get them too
    if (openSettings) ShowSettings();

    bool shown = false, robloxWasRunning = RobloxRunning();
    int failures = 0;
    LONGLONG retryAt = 0, lastCheck = 0;
    LARGE_INTEGER started;
    QueryPerformanceCounter(&started);
    LONGLONG nextUpdateCheck = started.QuadPart + g_freq.QuadPart * 20;   // 20 s after start, then every 6 hours
    while (!g_quit) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) g_quit = true;
            if (g_settings && IsDialogMessageW(g_settings, &m)) continue;
            if (g_advWnd && IsDialogMessageW(g_advWnd, &m)) continue;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (g_quit) break;

        // every 2 s: Roblox started (flags to any new version) or closed (pending quality and frame rate)
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (g_updCheck && now.QuadPart > nextUpdateCheck) {
            nextUpdateCheck = now.QuadPart + g_freq.QuadPart * 6 * 3600;
            CheckForUpdate();
        }
        if (now.QuadPart - lastCheck > g_freq.QuadPart * 2) {
            lastCheck = now.QuadPart;
            bool running = RobloxRunning();
            if (running && !robloxWasRunning) ApplyFlagsNow();
            if (!running && g_gbsPending) {
                ApplyGbs(EffectiveProfile() == 4 ? 0 : EffectiveProfile());
                SetPending(false);
                UpdateStatus();
            }
            robloxWasRunning = running;
        }

        HMONITOR mon = g_enabled && canBlur ? GameMonitor() : nullptr;
        if (!g_enabled) g_blurState = BS_OFF;
        else if (!canBlur) g_blurState = BS_NO_EXCLUDE;
        else if (!mon && g_blurState != BS_FAILED) g_blurState = BS_WAITING;
        static bool lastActive = false;
        if ((mon != nullptr) != lastActive) { lastActive = mon != nullptr; Log(lastActive ? "game in front" : "game not in front"); }
        static LONGLONG awaySince;
        if (!mon) {   // no game in front: nothing on screen and nothing processed; the set-up is kept for a minute,
                      // so switching back to the game brings the blur back at once
            if (shown) { ShowWindow(g_overlay, SW_HIDE); shown = false; awaySince = now.QuadPart; }
            if (g.dev && now.QuadPart - awaySince > g_freq.QuadPart * 60) FreeGpu();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
            continue;
        }
        if (!shown && g.dev && mon == g.monitor) {   // back to the game: start fresh from the next frame
            g.havePrev = false;
            g.lastPicture = 0;
            ShowWindow(g_overlay, SW_SHOWNOACTIVATE);
            SetWindowPos(g_overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            shown = true;
        }
        if (mon != g.monitor) {
            bool tried = now.QuadPart >= retryAt;
            if (!tried || !InitGpu(mon)) {
                if (tried) g_blurState = BS_FAILED;
                if (now.QuadPart >= retryAt) retryAt = now.QuadPart + g_freq.QuadPart * (failures < 5 ? 1 : 5);
                failures++;
                if (shown) { ShowWindow(g_overlay, SW_HIDE); shown = false; }
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
                continue;
            }
            failures = 0;
            shown = true;
        }
        g_blurState = BS_ACTIVE;
        if (!Step(8)) FreeGpu();   // capture lost (resolution change, secure desktop...): set up again
    }

    FreeGpu();
    if (g_settings) DestroyWindow(g_settings);
    Shell_NotifyIconW(NIM_DELETE, &g_tray);
    DestroyWindow(g_overlay);
    if (mutex) CloseHandle(mutex);
    return 0;
}
