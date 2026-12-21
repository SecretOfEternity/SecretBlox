// SecretBlox for Linux: motion blur and FastFlag optimizer for Roblox through Sober.
//
// Motion blur, "vulkan" mode (the default, any desktop): a Vulkan layer (vklayer.cpp) installed in Sober's own data
// folder blurs every frame inside Sober before it is shown: no delay, nothing on top of the game. This program keeps
// the layer installed and up to date and writes its settings.
//
// "overlay" mode (for Sober in OpenGL mode, KDE Plasma on Wayland only):
//   - a small KWin script tells SecretBlox which window is active, where it is and on which monitor (over D-Bus);
//   - while Sober is the active window, its picture is received from the ScreenCast portal (the same permission
//     screen-sharing apps ask for; KDE remembers it) through PipeWire;
//   - every new frame, the motion of every part of the picture is estimated on the GPU (block matching on a pyramid
//     of small grey-scale copies, coarse to fine, sub-pixel, cleaned and steadied over time), and each moving pixel is
//     blurred along its own motion; still pixels (HUD, chat, the player) are left alone;
//   - the result is shown in a click-through layer above the game (wlr-layer-shell), drawn only where things move.
// Only Sober's window is captured, so the overlay never sees itself. Nothing is injected into Sober or Roblox.
//
// Optimizer: writes Roblox's allowlisted FastFlags into Sober's config.json ("fflags"), keeping everything else,
// with a backup for --restore.
//
// Usage: secretblox                 start (normally from autostart)
//        secretblox --toggle        motion blur on / off
//        secretblox --amount 200    blur length in % of one frame's motion (25-400)
//        secretblox --profile auto|max|balanced|performance|none
//        secretblox --restore       Sober's original FastFlags back
//        secretblox --status        what it is doing
//        secretblox --mode vulkan|overlay
//        secretblox --language auto|it|en|ro|es|es-MX|pt|pt-BR|fr|fr-CA
//        secretblox --quit

#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#define namespace namespace_   // a parameter name in this C header
#include "proto/wlr-layer-shell-unstable-v1-client.h"
#undef namespace
#include "proto/fractional-scale-v1-client.h"
#include "proto/viewporter-client.h"
#include "proto/xdg-shell-client.h"
#include "pwcap.h"

#define VERSION "1.11.2 alpha"
#define SB_BUILD 24   // decides which version is newer (the update check compares it with version.txt on GitHub)
#define BUS_NAME "io.github.secretblox"

// ---------------------------------------------------------------- settings, log

static std::string g_cfgDir, g_cfgPath, g_statePath, g_logPath;
static bool g_enabled = false;   // the blur is a beta: off until turned on
static int g_amountPct = 200, g_maxBlurPx = 120, g_profile = 0;
static std::string g_games = "sober";     // window classes that get the blur (substring, ; separated)
static std::string g_mode = "vulkan";     // vulkan (layer inside Sober) or overlay (window capture + layer-shell)
static std::string g_language = "auto";   // auto, it, en, ro, es, es-MX, pt, pt-BR, fr, fr-CA
static bool g_it = false;                 // Italian texts (else English)
static bool g_updCheck = true;            // look for new versions
// more optimization options (0 = automatic: the profile decides); only FastFlags on Roblox's allowlist
struct Advanced { int renderer = 0, detail = 0, textures = 0, msaa = 0, grass = 0, lod = 0, voxel = 0, sky = 0; };
static Advanced g_adv;
struct UpdInfo { int build = 0; std::string version, linuxSha; };
static UpdInfo g_upd;   // the newest version published, when newer than this one (main thread only)
// Every text is written in Italian and English in the code; the other languages look the English text up in
// lang.inc (written by i18n/make.py from i18n/strings.txt). A text not found there stays in English.
static int g_lang = 2;   // 1 it, 2 en, 3 ro, 4 es, 5 es-MX, 6 pt, 7 pt-BR, 8 fr, 9 fr-CA
static const char* Tr(const char* it, const char* en);
#define TR(it, en) Tr(it, en)
static bool OverlayMode() { return g_mode == "overlay"; }

static const char* const kLangCodes[10] = {"auto", "it", "en", "ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"};
static int LangFromCode(const std::string& c) {   // "pt_BR.UTF-8", "es-MX", "fr" ... -> 1-9 (0: not one of ours)
    std::string l = c.substr(0, 2), r = c.size() >= 5 && (c[2] == '_' || c[2] == '-') ? c.substr(3, 2) : "";
    if (l == "it") return 1;
    if (l == "en") return 2;
    if (l == "ro") return 3;
    if (l == "es") return r.empty() || r == "ES" ? 4 : 5;   // other countries: Latin American Spanish
    if (l == "pt") return r == "BR" ? 7 : 6;
    if (l == "fr") return r == "CA" ? 9 : 8;
    return 0;
}
static void PickLanguage() {
    g_lang = g_language == "auto" ? 0 : LangFromCode(g_language);
    if (!g_lang) {
        const char* vars[] = {"LC_ALL", "LC_MESSAGES", "LANGUAGE", "LANG"};
        for (const char* v : vars) {
            const char* x = getenv(v);
            if (x && *x) { g_lang = LangFromCode(x); break; }
        }
    }
    if (!g_lang) g_lang = 2;
    g_it = g_lang == 1;
}

#include "lang.inc"
static const char* Tr(const char* it, const char* en) {
    if (g_lang == 1) return it;
    if (g_lang < 3 || g_lang > 9) return en;
    static std::unordered_map<std::string, int> index;
    if (index.empty())
        for (int i = 0; i < (int)(sizeof(kTrText) / sizeof(kTrText[0])); i++) index[kTrText[i][0]] = i;
    auto f = index.find(en);
    if (f == index.end()) return en;
    const char* const* row = kTrText[f->second];
    int c = g_lang - 2;   // 1 ro, 2 es, 3 es-MX, 4 pt, 5 pt-BR, 6 fr, 7 fr-CA
    const char* v = row[c];
    if (!v && (c == 3 || c == 5 || c == 7)) v = row[c - 1];
    return v ? v : en;
}
static std::string g_restoreToken;        // the portal's remembered permission
static bool g_testSource = false;         // testing: a synthetic moving picture instead of the portal
static int g_dumpFrame = 0;               // testing: save the overlay's picture at this frame

static void Log(const char* fmt, ...) {
    static FILE* f;
    if (!f && !g_logPath.empty()) f = fopen(g_logPath.c_str(), "w");
    char t[32];
    time_t now = time(nullptr);
    strftime(t, sizeof(t), "%H:%M:%S", localtime(&now));
    va_list ap;
    va_start(ap, fmt);
    char msg[1024];
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (f) { fprintf(f, "%s %s\n", t, msg); fflush(f); }
    if (isatty(2)) fprintf(stderr, "%s %s\n", t, msg);
}

static void MakeDirs(const std::string& d) {
    for (size_t i = 1; i <= d.size(); i++)
        if (i == d.size() || d[i] == '/') mkdir(d.substr(0, i).c_str(), 0755);
}

static bool ReadFile(const std::string& p, std::string& out) {
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char b[65536];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) out.append(b, n);
    fclose(f);
    return true;
}

static bool WriteFile(const std::string& p, const std::string& data) {   // via a temporary file: never half written
    std::string tmp = p + ".secretblox.tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    if (ok) ok = rename(tmp.c_str(), p.c_str()) == 0;
    if (!ok) unlink(tmp.c_str());
    return ok;
}

static bool Exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }

// (not atoi: with new glibc headers it needs glibc 2.38, which would leave out older distributions)
static int ToInt(const char* s) { return (int)atof(s); }

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void LoadConfig() {
    g_adv = Advanced();
    std::string s, line;
    bool had = ReadFile(g_cfgPath, s);
    size_t pos = 0;
    while (had && pos < s.size()) {
        size_t e = s.find('\n', pos);
        if (e == std::string::npos) e = s.size();
        line = s.substr(pos, e - pos);
        pos = e + 1;
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && k.back() == ' ') k.pop_back();
        while (!v.empty() && (v[0] == ' ')) v.erase(0, 1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
        if (k == "enabled") g_enabled = ToInt(v.c_str()) != 0;
        else if (k == "blur_amount") g_amountPct = Clamp(ToInt(v.c_str()), 25, 400);
        else if (k == "max_blur_px") g_maxBlurPx = Clamp(ToInt(v.c_str()), 8, 400);
        else if (k == "profile") g_profile = Clamp(ToInt(v.c_str()), 0, 4);
        else if (k == "games") g_games = v;
        else if (k == "mode") g_mode = v == "overlay" ? "overlay" : "vulkan";
        else if (k == "language") g_language = LangFromCode(v) ? kLangCodes[LangFromCode(v)] : "auto";
        else if (k == "update_check") g_updCheck = ToInt(v.c_str()) != 0;
        else if (k == "renderer") g_adv.renderer = v == "vulkan" ? 1 : v == "opengl" ? 2 : 0;
        else if (k == "detail") g_adv.detail = Clamp(ToInt(v.c_str()), 0, 4);
        else if (k == "textures") g_adv.textures = Clamp(ToInt(v.c_str()), 0, 4);
        else if (k == "msaa") g_adv.msaa = Clamp(ToInt(v.c_str()), 0, 3);
        else if (k == "grass") g_adv.grass = Clamp(ToInt(v.c_str()), 0, 3);
        else if (k == "lod") g_adv.lod = Clamp(ToInt(v.c_str()), 0, 3);
        else if (k == "voxel") g_adv.voxel = ToInt(v.c_str()) != 0;
        else if (k == "sky") g_adv.sky = ToInt(v.c_str()) != 0;
    }
    PickLanguage();
    std::string st;
    if (ReadFile(g_statePath, st)) {
        while (!st.empty() && (st.back() == '\n' || st.back() == '\r')) st.pop_back();
        g_restoreToken = st;
    }
}

static void SaveConfig() {
    char b[3072];
    snprintf(b, sizeof(b),
             "# SecretBlox for Linux / per Linux\n"
             "# enabled: motion blur on (1) / off (0)\n"
             "enabled=%d\n"
             "# blur_amount: trail length, %% of one frame's motion (25-400)\n"
             "blur_amount=%d\n"
             "# max_blur_px: longest trail in pixels\n"
             "max_blur_px=%d\n"
             "# profile: 0 automatic, 1 max quality, 2 balanced, 3 max performance, 4 leave Sober alone\n"
             "profile=%d\n"
             "# mode: vulkan (inside Sober, recommended) or overlay (Sober in OpenGL mode, KDE Plasma only)\n"
             "mode=%s\n"
             "# language: auto, it, en, ro, es, es-MX, pt, pt-BR, fr, fr-CA\n"
             "language=%s\n"
             "# games: window classes that get the motion blur in overlay mode (separated by ;)\n"
             "games=%s\n"
             "# update_check: tell me when a new version comes out (1) / don't (0)\n"
             "update_check=%d\n"
             "# More optimization options, 0 = automatic (the profile decides). Change them with\n"
             "# secretblox --set name=value (or edit here, then secretblox --set reload=1)\n"
             "# renderer: auto, vulkan, opengl (with opengl the motion blur does not work: it needs Vulkan)\n"
             "renderer=%s\n"
             "# detail: graphics detail 0 auto, 1 low, 2 medium, 3 high, 4 highest\n"
             "detail=%d\n"
             "# textures: 0 auto, 1 low, 2 medium, 3 high, 4 highest\n"
             "textures=%d\n"
             "# msaa: anti-aliasing 0 auto, 1 off, 2 2x, 3 4x\n"
             "msaa=%d\n"
             "# grass: 0 auto, 1 as in the game, 2 still, 3 no grass\n"
             "grass=%d\n"
             "# lod: detail distance 0 auto, 1 near (more FPS), 2 medium, 3 far (more detail)\n"
             "lod=%d\n"
             "# voxel: 1 = simpler lighting (voxel lighting paused, more FPS)\n"
             "voxel=%d\n"
             "# sky: 1 = plain grey sky (more FPS on weak PCs)\n"
             "sky=%d\n",
             (int)g_enabled, g_amountPct, g_maxBlurPx, g_profile, g_mode.c_str(), g_language.c_str(), g_games.c_str(),
             (int)g_updCheck, g_adv.renderer == 1 ? "vulkan" : g_adv.renderer == 2 ? "opengl" : "auto", g_adv.detail,
             g_adv.textures, g_adv.msaa, g_adv.grass, g_adv.lod, g_adv.voxel, g_adv.sky);
    WriteFile(g_cfgPath, b);
}

static bool IsGame(const std::string& cls) {
    std::string c = cls;
    for (auto& ch : c) ch = (char)tolower((unsigned char)ch);
    size_t p = 0;
    while (p <= g_games.size()) {
        size_t e = g_games.find(';', p);
        if (e == std::string::npos) e = g_games.size();
        std::string g = g_games.substr(p, e - p);
        for (auto& ch : g) ch = (char)tolower((unsigned char)ch);
        while (!g.empty() && g[0] == ' ') g.erase(0, 1);
        while (!g.empty() && g.back() == ' ') g.pop_back();
        if (!g.empty() && c.find(g) != std::string::npos) return true;
        p = e + 1;
    }
    return false;
}

// ---------------------------------------------------------------- optimizer: Sober's FastFlags

struct FlagDef { const char* key; const char* val[3]; };
// Only flags on Roblox's allowlist; nullptr = keep what was there before. "Max quality" sharpens the textures but
// leaves the costly things (forced MSAA, long detail distances) to the game, so it never lowers the frame rate.
static const FlagDef kFlags[] = {
    {"DFFlagTextureQualityOverrideEnabled", {"true", "true", "true"}},
    {"DFIntTextureQualityOverride", {"3", "2", "1"}},
    {"FIntDebugForceMSAASamples", {nullptr, "1", "1"}},
    {"DFIntCSGLevelOfDetailSwitchingDistance", {nullptr, "2000", "100"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL12", {nullptr, "1000", "75"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL23", {nullptr, "1500", "100"}},
    {"DFIntCSGLevelOfDetailSwitchingDistanceL34", {nullptr, "2500", "150"}},
    {"FIntGrassMovementReducedMotionFactor", {nullptr, "50", "0"}},
    {"FIntFRMMinGrassDistance", {nullptr, nullptr, "0"}},
    {"FIntFRMMaxGrassDistance", {nullptr, nullptr, "0"}},
    {"DFFlagDebugPauseVoxelizer", {nullptr, nullptr, "true"}},
    {"DFIntDebugFRMQualityLevelOverride", {nullptr, nullptr, "5"}},   // graphics level 1-21: low, steady frame rate
};
static const char* ProfileName(int p) {
    static const char* it[5] = {"automatico", "qualita' massima", "bilanciato", "prestazioni massime", "non modificare Sober"};
    static const char* en[5] = {"automatic", "max quality", "balanced", "max performance", "leave Sober alone"};
    p = p < 0 || p > 4 ? 0 : p;
    return TR(it[p], en[p]);
}
static int g_tier = 2;   // the profile that fits this PC (found once OpenGL runs)
static std::string g_gpuName = "?";

typedef std::vector<std::pair<std::string, std::string>> Flags;

// Skips spaces and // or /* */ comments (Sober's config.json has comments)
static size_t SkipWs(const std::string& s, size_t i) {
    for (;;) {
        while (i < s.size() && isspace((unsigned char)s[i])) i++;
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') { while (i < s.size() && s[i] != '\n') i++; continue; }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            size_t e = s.find("*/", i + 2);
            i = e == std::string::npos ? s.size() : e + 2;
            continue;
        }
        return i;
    }
}

static size_t SkipString(const std::string& s, size_t i) {   // i at the opening quote; returns past the closing one
    for (i++; i < s.size() && s[i] != '"'; i += s[i] == '\\' ? 2 : 1) {}
    return i + 1;
}

static size_t SkipValue(const std::string& s, size_t i) {
    if (i >= s.size()) return i;
    if (s[i] == '"') return SkipString(s, i);
    if (s[i] == '{' || s[i] == '[') {
        int depth = 0;
        while (i < s.size()) {
            i = SkipWs(s, i);
            if (i >= s.size()) break;
            char c = s[i];
            if (c == '"') { i = SkipString(s, i); continue; }
            if (c == '{' || c == '[') depth++;
            if (c == '}' || c == ']') { if (--depth == 0) return i + 1; }
            i++;
        }
        return i;
    }
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && !isspace((unsigned char)s[i])) i++;
    return i;
}

// The "fflags" object of the top-level object: [start, end) of its braces, or false.
static bool FindFflags(const std::string& s, size_t& a, size_t& b, size_t& topOpen) {
    size_t i = SkipWs(s, 0);
    if (i >= s.size() || s[i] != '{') return false;
    topOpen = i++;
    for (;;) {
        i = SkipWs(s, i);
        if (i >= s.size() || s[i] == '}') return false;
        if (s[i] != '"') return false;
        size_t ke = SkipString(s, i);
        std::string key = s.substr(i + 1, ke - i - 2);
        i = SkipWs(s, ke);
        if (i >= s.size() || s[i] != ':') return false;
        i = SkipWs(s, i + 1);
        size_t ve = SkipValue(s, i);
        if (key == "fflags" && s[i] == '{') { a = i; b = ve; return true; }
        i = SkipWs(s, ve);
        if (i < s.size() && s[i] == ',') i++;
    }
}

static bool ParseFlagObject(const std::string& s, Flags& out) {   // s: "{ ... }"
    out.clear();
    size_t i = SkipWs(s, 0);
    if (i >= s.size() || s[i] != '{') return false;
    i++;
    for (;;) {
        i = SkipWs(s, i);
        if (i >= s.size()) return false;
        if (s[i] == '}') return true;
        if (s[i] != '"') return false;
        size_t ke = SkipString(s, i);
        std::string k = s.substr(i + 1, ke - i - 2);
        i = SkipWs(s, ke);
        if (i >= s.size() || s[i] != ':') return false;
        i = SkipWs(s, i + 1);
        size_t ve = SkipValue(s, i);
        out.push_back({k, s.substr(i, ve - i)});
        i = SkipWs(s, ve);
        if (i < s.size() && s[i] == ',') i++;
    }
}

static std::string WriteFlagObject(const Flags& f, const std::string& indent) {
    if (f.empty()) return "{}";
    std::string o = "{\n";
    for (size_t i = 0; i < f.size(); i++)
        o += indent + "    \"" + f[i].first + "\": " + f[i].second + (i + 1 < f.size() ? ",\n" : "\n");
    return o + indent + "}";
}

static std::string SoberConfig() {
    const char* home = getenv("HOME");
    return std::string(home ? home : "") + "/.var/app/org.vinegarhq.Sober/config/sober/config.json";
}

static void SetFlag(Flags& f, const char* k, const std::string* v) {
    for (size_t i = 0; i < f.size(); i++)
        if (f[i].first == k) {
            if (v) f[i].second = *v;
            else f.erase(f.begin() + i);
            return;
        }
    if (v) f.push_back({k, *v});
}

static const std::string* FindFlag(const Flags& f, const char* k) {
    for (auto& p : f)
        if (p.first == k) return &p.second;
    return nullptr;
}

// flags only the extra options set (also SecretBlox's, so they are put back when it is undone)
static const char* kExtraKeys[] = {"FFlagDebugGraphicsPreferVulkan", "FFlagDebugGraphicsPreferOpenGL", "FFlagDebugSkyGray"};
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
static bool AdvAny() {
    const Advanced& a = g_adv;
    return a.renderer || a.detail || a.textures || a.msaa || a.grass || a.lod || a.voxel || a.sky;
}
// What SecretBlox wants in Sober's flags: the profile's (1-3; 4 = none), then the extra options (same as on Windows)
static Wanted WantedFlags(int prof) {
    Wanted w;
    if (prof >= 1 && prof <= 3)
        for (auto& d : kFlags)
            if (d.val[prof - 1]) Want(w, d.key, d.val[prof - 1]);
    const Advanced& a = g_adv;
    if (a.renderer == 1) Want(w, "FFlagDebugGraphicsPreferVulkan", "true");
    if (a.renderer == 2) Want(w, "FFlagDebugGraphicsPreferOpenGL", "true");
    static const char* detail[5] = {nullptr, "3", "8", "14", "21"};
    if (a.detail) Want(w, "DFIntDebugFRMQualityLevelOverride", detail[a.detail]);
    static const char* tex[5] = {nullptr, "0", "1", "2", "3"};
    if (a.textures) {
        Want(w, "DFFlagTextureQualityOverrideEnabled", "true");
        Want(w, "DFIntTextureQualityOverride", tex[a.textures]);
    }
    static const char* msaa[4] = {nullptr, "1", "2", "4"};
    if (a.msaa) Want(w, "FIntDebugForceMSAASamples", msaa[a.msaa]);
    if (a.grass) {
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
    if (a.voxel) Want(w, "DFFlagDebugPauseVoxelizer", "true");
    if (a.sky) Want(w, "FFlagDebugSkyGray", "true");
    return w;
}

// prof 1-3 writes that profile's flags (4: only the extra options); 0 puts the original values back. Everything else
// in the file stays as it is.
static bool ApplySober(int prof) {
    std::string path = SoberConfig(), bak = path + ".secretblox.bak", s, orig;
    if (!ReadFile(path, s)) { Log("optimizer: Sober's config.json not found (Sober not started yet?)"); return false; }
    if (!Exists(bak)) {
        if (!prof) return true;
        if (!WriteFile(bak, s)) return false;
    }
    ReadFile(bak, orig);
    Flags of, f;
    size_t a, b, top;
    if (FindFflags(orig, a, b, top)) ParseFlagObject(orig.substr(a, b - a), of);
    bool have = FindFflags(s, a, b, top);
    if (have && !ParseFlagObject(s.substr(a, b - a), f)) { Log("optimizer: cannot read Sober's fflags, left alone"); return false; }
    if (!have && top == std::string::npos) return false;
    Wanted want = prof ? WantedFlags(prof) : Wanted();
    std::vector<const char*> keys;
    for (auto& d : kFlags) keys.push_back(d.key);
    for (auto k : kExtraKeys) keys.push_back(k);
    for (auto k : keys) {
        const std::string* v = nullptr;
        for (auto& x : want)
            if (x.first == k) v = &x.second;
        if (v) SetFlag(f, k, v);
        else SetFlag(f, k, FindFlag(of, k));
    }
    if (have) {
        s.replace(a, b - a, WriteFlagObject(f, "    "));
    } else {
        size_t t = SkipWs(s, 0);
        if (t >= s.size() || s[t] != '{') return false;
        bool emptyObj = s[SkipWs(s, t + 1)] == '}';
        s.insert(t + 1, "\n    \"fflags\": " + WriteFlagObject(f, "    ") + (emptyObj ? "\n" : ","));
    }
    bool ok = WriteFile(path, s);
    if (ok && !prof) unlink(bak.c_str());
    Log("optimizer: Sober %s (%s)", prof ? "flags written" : "flags restored", prof ? (prof == 4 ? "options only" : ProfileName(prof)) : "");
    return ok;
}

static int EffectiveProfile() { return g_profile == 0 ? g_tier : g_profile; }

static void ApplyProfile() { ApplySober(EffectiveProfile() == 4 && !AdvAny() ? 0 : EffectiveProfile()); }

// ---------------------------------------------------------------- Wayland, EGL

struct Output { wl_output* o; uint32_t id; std::string name; int scale = 1; };
static wl_display* g_dpy;
static wl_compositor* g_comp;
static zwlr_layer_shell_v1* g_layerShell;
static wp_fractional_scale_manager_v1* g_fracMgr;
static wp_viewporter* g_viewporter;
static xdg_wm_base* g_wm;
static wl_shm* g_shm;
static std::vector<Output*> g_outputs;

static void out_geometry(void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {}
static void out_mode(void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {}
static void out_done(void*, wl_output*) {}
static void out_scale(void* d, wl_output*, int32_t s) { ((Output*)d)->scale = s; }
static void out_name(void* d, wl_output*, const char* n) { ((Output*)d)->name = n; }
static void out_desc(void*, wl_output*, const char*) {}
static const wl_output_listener kOutL = {out_geometry, out_mode, out_done, out_scale, out_name, out_desc};

static void wm_ping(void*, xdg_wm_base* w, uint32_t serial) { xdg_wm_base_pong(w, serial); }
static const xdg_wm_base_listener kWmL = {wm_ping};

static void reg_global(void*, wl_registry* r, uint32_t id, const char* iface, uint32_t ver) {
    if (!strcmp(iface, wl_compositor_interface.name)) g_comp = (wl_compositor*)wl_registry_bind(r, id, &wl_compositor_interface, 4);
    else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
        g_layerShell = (zwlr_layer_shell_v1*)wl_registry_bind(r, id, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    else if (!strcmp(iface, wp_fractional_scale_manager_v1_interface.name))
        g_fracMgr = (wp_fractional_scale_manager_v1*)wl_registry_bind(r, id, &wp_fractional_scale_manager_v1_interface, 1);
    else if (!strcmp(iface, wp_viewporter_interface.name))
        g_viewporter = (wp_viewporter*)wl_registry_bind(r, id, &wp_viewporter_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        g_wm = (xdg_wm_base*)wl_registry_bind(r, id, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(g_wm, &kWmL, nullptr);
    } else if (!strcmp(iface, wl_shm_interface.name)) g_shm = (wl_shm*)wl_registry_bind(r, id, &wl_shm_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name)) {
        Output* o = new Output;
        o->id = id;
        o->o = (wl_output*)wl_registry_bind(r, id, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(o->o, &kOutL, o);
        g_outputs.push_back(o);
    }
}
static void reg_remove(void*, wl_registry*, uint32_t id) {
    for (size_t i = 0; i < g_outputs.size(); i++)
        if (g_outputs[i]->id == id) { g_outputs.erase(g_outputs.begin() + i); break; }   // (leaked: rare)
}
static const wl_registry_listener kRegL = {reg_global, reg_remove};

static EGLDisplay g_egl = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLConfig g_cfg;

struct Overlay {
    Output* out = nullptr;
    wl_surface* surf = nullptr;
    zwlr_layer_surface_v1* ls = nullptr;
    wp_fractional_scale_v1* frac = nullptr;
    wp_viewport* vp = nullptr;
    wl_egl_window* ew = nullptr;
    EGLSurface es = EGL_NO_SURFACE;
    int lw = 0, lh = 0, bw = 0, bh = 0;
    double scale = 1;
    bool configured = false;
};
static Overlay g_ov;

static void ResizeOverlay() {
    Overlay& o = g_ov;
    if (!o.configured || !o.lw) return;
    double sc = o.frac || o.vp ? o.scale : (o.out ? o.out->scale : 1);
    int bw = (int)lround(o.lw * sc), bh = (int)lround(o.lh * sc);
    if (!o.vp) { int is = o.out ? o.out->scale : 1; bw = o.lw * is; bh = o.lh * is; wl_surface_set_buffer_scale(o.surf, is); }
    else wp_viewport_set_destination(o.vp, o.lw, o.lh);
    if (!o.ew) {
        o.ew = wl_egl_window_create(o.surf, bw, bh);
        o.es = eglCreateWindowSurface(g_egl, g_cfg, (EGLNativeWindowType)o.ew, nullptr);
        if (o.es == EGL_NO_SURFACE) Log("eglCreateWindowSurface failed 0x%x", eglGetError());
    } else if (bw != o.bw || bh != o.bh) {
        wl_egl_window_resize(o.ew, bw, bh, 0, 0);
    }
    o.bw = bw;
    o.bh = bh;
}

static void ls_configure(void*, zwlr_layer_surface_v1* ls, uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    g_ov.lw = (int)w;
    g_ov.lh = (int)h;
    g_ov.configured = true;
    ResizeOverlay();
    Log("overlay %dx%d (buffer %dx%d, scale %.2f) on %s", g_ov.lw, g_ov.lh, g_ov.bw, g_ov.bh, g_ov.scale,
        g_ov.out ? g_ov.out->name.c_str() : "?");
}
static void ls_closed(void*, zwlr_layer_surface_v1*);
static const zwlr_layer_surface_v1_listener kLsL = {ls_configure, ls_closed};
static void frac_pref(void*, wp_fractional_scale_v1*, uint32_t s120) { g_ov.scale = s120 / 120.0; ResizeOverlay(); }
static const wp_fractional_scale_v1_listener kFracL = {frac_pref};

static void DestroyOverlay() {
    Overlay& o = g_ov;
    if (o.es != EGL_NO_SURFACE) {
        eglMakeCurrent(g_egl, EGL_NO_SURFACE, EGL_NO_SURFACE, g_ctx);
        eglDestroySurface(g_egl, o.es);
    }
    if (o.ew) wl_egl_window_destroy(o.ew);
    if (o.vp) wp_viewport_destroy(o.vp);
    if (o.frac) wp_fractional_scale_v1_destroy(o.frac);
    if (o.ls) zwlr_layer_surface_v1_destroy(o.ls);
    if (o.surf) wl_surface_destroy(o.surf);
    o = Overlay();
    wl_display_flush(g_dpy);
}
static void ls_closed(void*, zwlr_layer_surface_v1*) { DestroyOverlay(); }

// A click-through layer over the whole monitor, above everything (fullscreen games included).
static void CreateOverlay(Output* out) {
    DestroyOverlay();
    Overlay& o = g_ov;
    o.out = out;
    o.scale = out ? out->scale : 1;
    o.surf = wl_compositor_create_surface(g_comp);
    if (g_fracMgr) {
        o.frac = wp_fractional_scale_manager_v1_get_fractional_scale(g_fracMgr, o.surf);
        wp_fractional_scale_v1_add_listener(o.frac, &kFracL, nullptr);
    }
    if (g_viewporter) o.vp = wp_viewporter_get_viewport(g_viewporter, o.surf);
    wl_region* empty = wl_compositor_create_region(g_comp);
    wl_surface_set_input_region(o.surf, empty);   // never takes the mouse
    wl_region_destroy(empty);
    o.ls = zwlr_layer_shell_v1_get_layer_surface(g_layerShell, o.surf, out ? out->o : nullptr,
                                                 ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "secretblox");
    zwlr_layer_surface_v1_add_listener(o.ls, &kLsL, nullptr);
    zwlr_layer_surface_v1_set_anchor(o.ls, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                               ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(o.ls, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(o.ls, 0);
    zwlr_layer_surface_v1_set_size(o.ls, 0, 0);
    wl_surface_commit(o.surf);
    wl_display_flush(g_dpy);
}

static bool InitEgl() {
    auto getDisp = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    g_egl = getDisp ? getDisp(EGL_PLATFORM_WAYLAND_KHR, g_dpy, nullptr) : eglGetDisplay((EGLNativeDisplayType)g_dpy);
    EGLint maj, min;
    if (g_egl == EGL_NO_DISPLAY || !eglInitialize(g_egl, &maj, &min)) { Log("EGL init failed"); return false; }
    if (!eglBindAPI(EGL_OPENGL_API)) { Log("no desktop OpenGL"); return false; }
    const EGLint attr[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8,
                           EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLint n = 0;
    if (!eglChooseConfig(g_egl, attr, &g_cfg, 1, &n) || n < 1) { Log("no EGL config with alpha"); return false; }
    const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                              EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    g_ctx = eglCreateContext(g_egl, g_cfg, EGL_NO_CONTEXT, ctxAttr);
    if (g_ctx == EGL_NO_CONTEXT) { Log("OpenGL 3.3 context failed 0x%x", eglGetError()); return false; }
    if (!eglMakeCurrent(g_egl, EGL_NO_SURFACE, EGL_NO_SURFACE, g_ctx)) { Log("surfaceless context not supported"); return false; }
    Log("OpenGL: %s / %s", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
    return true;
}

// The PC's graphics: which profile fits (1 max quality, 2 balanced, 3 performance)
static void DetectHardware() {
    const char* r = (const char*)glGetString(GL_RENDERER);
    g_gpuName = r ? r : "?";
    std::string lr = g_gpuName;
    for (auto& c : lr) c = (char)tolower((unsigned char)c);
    double vram = 0;
    GLint kb = 0;
    while (glGetError() != GL_NO_ERROR) {}
    glGetIntegerv(0x9048 /* GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX */, &kb);
    if (glGetError() == GL_NO_ERROR && kb > 0) vram = kb / 1048576.0;
    for (int i = 0; i < 4 && vram == 0; i++) {   // AMD: sysfs
        char p[96];
        snprintf(p, sizeof(p), "/sys/class/drm/card%d/device/mem_info_vram_total", i);
        std::string v;
        if (ReadFile(p, v)) vram = atof(v.c_str()) / 1073741824.0;
    }
    double ram = 0;
    std::string mi;
    if (ReadFile("/proc/meminfo", mi)) {
        size_t p = mi.find("MemTotal:");
        if (p != std::string::npos) ram = atof(mi.c_str() + p + 9) / 1048576.0;
    }
    bool integrated = lr.find("llvmpipe") != std::string::npos ||
                      (lr.find("intel") != std::string::npos && lr.find("arc") == std::string::npos) ||
                      (vram > 0 && vram < 1.5);
    if (vram == 0 && !integrated) vram = 4;   // unknown: assume a mid-range card
    g_tier = integrated || vram < 3 || ram < 6 ? 3 : vram >= 5.5 && ram >= 11 ? 1 : 2;
    Log("hardware: %s, %.1f GB video, %.1f GB RAM -> profile %s", g_gpuName.c_str(), vram, ram, ProfileName(g_tier));
}

// ---------------------------------------------------------------- shaders (the same as the Windows version)

static const char* kVs = R"(#version 330 core
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
})";

static const char* kCommon = R"(#version 330 core
uniform sampler2D t0, t1, t2, t3;
uniform vec2 srcSize, dstSize, vpOrigin;
uniform float amount, maxLen, lambda, seed, level;
out vec4 outColor;
float LoadL(sampler2D t, ivec2 p) { return texelFetch(t, clamp(p, ivec2(0), ivec2(srcSize) - 1), 0).r; }
vec2 LoadM(ivec2 p) { return texelFetch(t0, clamp(p, ivec2(0), ivec2(srcSize) - 1), 0).xy; }
float Sad5(float c[25], ivec2 p, ivec2 d) {
    float s = 0.0;
    for (int j = 0; j < 25; j++) s += abs(c[j] - LoadL(t1, p + ivec2(j % 5 - 2, j / 5 - 2) - d));
    return s;
}
float Sad3(float c[9], ivec2 p, ivec2 d) {
    float s = 0.0;
    for (int j = 0; j < 9; j++) s += abs(c[j] - LoadL(t1, p + ivec2(j % 3 - 1, j / 3 - 1) - d));
    return s;
}
float LoadLF(sampler2D t, vec2 q) {
    vec2 f = floor(q), a = q - f;
    ivec2 i = ivec2(f);
    return mix(mix(LoadL(t, i), LoadL(t, i + ivec2(1, 0)), a.x), mix(LoadL(t, i + ivec2(0, 1)), LoadL(t, i + ivec2(1, 1)), a.x), a.y);
}
float Sad3F(float c[9], ivec2 p, vec2 d) {
    float s = 0.0;
    for (int j = 0; j < 9; j++) s += abs(c[j] - LoadLF(t1, vec2(p + ivec2(j % 3 - 1, j / 3 - 1)) - d));
    return s;
}
// the camera's motion in GRID_X x GRID_Y zones (GlobalFit): at a spot of the screen (0..1), between the zone centres
#define GRID_X 4
#define GRID_Y 3
vec4 GlobalAt(sampler2D g, vec2 uv) {
    vec2 f = clamp(uv * vec2(GRID_X, GRID_Y) - 0.5, vec2(0.0), vec2(GRID_X - 1, GRID_Y - 1));
    ivec2 i = min(ivec2(f), ivec2(GRID_X - 2, GRID_Y - 2));
    vec2 a = f - vec2(i);
    return mix(mix(texelFetch(g, i, 0), texelFetch(g, i + ivec2(1, 0), 0), a.x),
               mix(texelFetch(g, i + ivec2(0, 1), 0), texelFetch(g, i + ivec2(1, 1), 0), a.x), a.y);
}
// the camera's overall motion carried down the pyramid in .zw (full-size pixels, scaled by its confidence)
vec2 GlobalFull(ivec2 p) { return texelFetch(t2, clamp(p / 2, ivec2(0), textureSize(t2, 0) - 1), 0).zw; }
ivec2 PredictedAt(ivec2 q) {
    ivec2 sz = textureSize(t2, 0);
    q = clamp(q, ivec2(0), sz - 1);
    return ivec2(round(texelFetch(t2, q, 0).xy * 2.0));
}
ivec2 Predicted(ivec2 p) { return PredictedAt(p / 2); }
ivec2 Temporal(ivec2 p) {
    ivec2 sz = textureSize(t3, 0);
    ivec2 q = clamp(ivec2((vec2(p) + 0.5) * level), ivec2(0), sz - 1);
    return ivec2(round(texelFetch(t3, q, 0).xy / level));
}
float Contrast(float c[25], int n) {
    float m = 0.0;
    for (int j = 0; j < n; j++) m += c[j];
    m /= float(n);
    float s = 0.0;
    for (int k = 0; k < n; k++) s += abs(c[k] - m);
    return s / float(n);
}
)";

static const char* kFs[] = {
// 0 LumaFromColor (rgb from t0; srcSize = frame size)
R"(void main() {
    vec2 base = (gl_FragCoord.xy - 0.5) * 4.0;
    vec2 inv = 1.0 / srcSize;
    const vec3 k = vec3(0.299, 0.587, 0.114);
    float s = dot(texture(t0, (base + vec2(1, 1)) * inv).rgb, k) + dot(texture(t0, (base + vec2(3, 1)) * inv).rgb, k) +
              dot(texture(t0, (base + vec2(1, 3)) * inv).rgb, k) + dot(texture(t0, (base + vec2(3, 3)) * inv).rgb, k);
    outColor = vec4(s * 0.25);
})",
// 1 LumaDown: half size with a 4x4 binomial filter (a 2x2 average lets fences and bricks fold into a moire)
R"(void main() {
    const float k[4] = float[4](1.0, 3.0, 3.0, 1.0);
    ivec2 q = ivec2(gl_FragCoord.xy) * 2 - 1;
    float s = 0.0;
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) s += k[x] * k[y] * LoadL(t0, q + ivec2(x, y));
    outColor = vec4(s / 64.0);
})",
// 2 LumaSoft: 1/8 size, Gaussian (sigma 2 texels of the 1/4 level): what the camera's overall motion is measured on
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    float s = 0.0, wsum = 0.0;
    for (int y = -4; y <= 5; y++)
        for (int x = -4; x <= 5; x++) {
            vec2 o = vec2(x, y) - 0.5;
            float w = exp(-dot(o, o) / 8.0);
            s += w * LoadL(t0, p * 2 + ivec2(x, y));
            wsum += w;
        }
    outColor = vec4(s / wsum);
})",
// 3 Global: the camera's motion in 4 x 3 zones: for each zone and shift in -12..12 at 1/8 size, the mean difference
// over the zone (25 x 25 shifts per zone, zones side by side: 100 x 75)
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 zone = p / 25;
    ivec2 d = p - zone * 25 - ivec2(12);
    ivec2 sz = ivec2(srcSize);
    ivec2 z0 = zone * sz / ivec2(GRID_X, GRID_Y), z1 = (zone + 1) * sz / ivec2(GRID_X, GRID_Y);
    int st = max(1, int(ceil(sqrt(float((z1.x - z0.x) * (z1.y - z0.y)) / 3000.0))));
    float s = 0.0, n = 0.0;
    for (int y = max(z0.y, d.y); y < min(z1.y, sz.y + d.y); y += st)
        for (int x = max(z0.x, d.x); x < min(z1.x, sz.x + d.x); x += st) {
            s += abs(texelFetch(t0, ivec2(x, y), 0).r - texelFetch(t1, ivec2(x, y) - d, 0).r);
            n += 1.0;
        }
    outColor = vec4(n > 0.0 ? s / n : 0.0);
})",
// 4 GlobalFit: the zones' motions made into one smooth motion (shift + rotation + zoom + tilt), robust to zones that
// got it wrong; a zone that agrees keeps its own motion (parallax), the others take the fit's. One pixel per zone.
R"(void main() {
    ivec2 me = ivec2(gl_FragCoord.xy);
    const int N = GRID_X * GRID_Y;
    vec2 v[N], q[N];
    float c[N], w[N];
    float csum = 0.0;
    for (int k = 0; k < N; k++) {
        ivec2 z = ivec2(k % GRID_X, k / GRID_X);
        vec4 t = texelFetch(t0, z, 0);
        v[k] = t.xy; c[k] = t.z; w[k] = t.z;
        q[k] = (vec2(z) + 0.5) / vec2(GRID_X, GRID_Y) - 0.5;
        csum += t.z;
    }
    vec3 ax = vec3(0.0), ay = vec3(0.0);
    bool fit = csum >= 2.0;
    for (int it = 0; it < 4 && fit; it++) {
        mat3 m = mat3(0.0);
        vec3 bx = vec3(0.0), by = vec3(0.0);
        for (int k = 0; k < N; k++) {
            vec3 f = vec3(1.0, q[k]);
            m += w[k] * outerProduct(f, f);
            bx += w[k] * v[k].x * f;
            by += w[k] * v[k].y * f;
        }
        if (abs(determinant(m)) < 1e-6) {
            if (m[0][0] < 1e-4) { fit = false; break; }
            ax = vec3(bx.x / m[0][0], 0.0, 0.0);
            ay = vec3(by.x / m[0][0], 0.0, 0.0);
        } else {
            mat3 inv = inverse(m);
            ax = inv * bx;
            ay = inv * by;
        }
        for (int k = 0; k < N; k++) {
            float e = length(v[k] - vec2(dot(ax, vec3(1.0, q[k])), dot(ay, vec3(1.0, q[k])))) / 1.5;
            w[k] = c[k] / (1.0 + e * e);
        }
    }
    float wsum = 0.0;
    for (int k = 0; k < N; k++) wsum += w[k];
    int idx = me.y * GRID_X + me.x;
    vec4 o = vec4(v[idx], c[idx], 0.0);
    if (fit) {
        vec2 mdl = vec2(dot(ax, vec3(1.0, q[idx])), dot(ay, vec3(1.0, q[idx])));
        if (!(c[idx] > 0.3 && length(v[idx] - mdl) < 2.0)) o = vec4(mdl, clamp(wsum / 4.0, 0.0, 1.0), 0.0);
    }
    outColor = o;
})",
// 5 GlobalPick: per zone (one pixel each), the best shift (sub-pixel) and how sure it is; t1 = last frame's zones
R"(ivec2 gZone;
float G(ivec2 i) { return texelFetch(t0, gZone * 25 + i, 0).r; }
void main() {
    gZone = ivec2(gl_FragCoord.xy);
    float b = 1e9;
    ivec2 bi = ivec2(12);
    for (int y = 0; y < 25; y++)
        for (int x = 0; x < 25; x++)
            if (G(ivec2(x, y)) < b) { b = G(ivec2(x, y)); bi = ivec2(x, y); }
    float mx = 0.0, my = 0.0;
    for (int k = 0; k < 25; k++) { mx += G(ivec2(k, bi.y)); my += G(ivec2(bi.x, k)); }
    mx /= 25.0;
    my /= 25.0;
    float tol = 0.05 * max(min(mx, my) - b, 0.0);
    vec4 prev = texelFetch(t1, gZone, 0);
    vec2 ref = prev.z > 0.3 ? prev.xy : vec2(0.0);
    float bestD = 1e9;
    ivec2 pick = bi;
    for (int y = 0; y < 25; y++)
        for (int x = 0; x < 25; x++) {
            float s = G(ivec2(x, y));
            if (s > b + tol) continue;
            float dd = length(vec2(x - 12, y - 12) - ref) + s / max(b + tol, 1e-6) * 1e-3;
            if (dd < bestD) { bestD = dd; pick = ivec2(x, y); }
        }
    bi = pick;
    float b0 = G(bi);
    vec2 sub = vec2(0.0);
    if (bi.x > 0 && bi.x < 24) {
        float l = G(bi - ivec2(1, 0)), r = G(bi + ivec2(1, 0)), dn = 2.0 * (max(l, r) - b0);
        if (dn > 1e-6) sub.x = clamp((l - r) / dn, -0.5, 0.5);
    }
    if (bi.y > 0 && bi.y < 24) {
        float u = G(bi - ivec2(0, 1)), w = G(bi + ivec2(0, 1)), dn = 2.0 * (max(u, w) - b0);
        if (dn > 1e-6) sub.y = clamp((u - w) / dn, -0.5, 0.5);
    }
    float cx = mx > 1e-5 ? (mx - b0) / mx : 0.0, cy = my > 1e-5 ? (my - b0) / my : 0.0;
    outColor = vec4(vec2(bi - 12) + sub, clamp(min(cx, cy) * 2.5, 0.0, 1.0), 0.0);
})",
// 6 MotionCoarse: around the camera's overall motion (t2), costs grow with the distance from it
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    float c[25];
    for (int j = 0; j < 25; j++) c[j] = LoadL(t0, p + ivec2(j % 5 - 2, j / 5 - 2));
    vec4 g = GlobalAt(t2, gl_FragCoord.xy / srcSize);   // t2: the zones' fit
    vec2 gv = g.xy * 0.25 * g.z;
    ivec2 gc = ivec2(round(gv));
    float best = Sad5(c, p, ivec2(0)) + lambda * 25.0 * length(gv);
    ivec2 bd = ivec2(0);
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            ivec2 d = gc + ivec2(dx, dy);
            float s = Sad5(c, p, d) + lambda * 25.0 * length(vec2(d) - gv);
            if (s < best) { best = s; bd = d; }
        }
    ivec2 tc = Temporal(p);
    float st = Sad5(c, p, tc) + lambda * 25.0 * 0.5 * length(vec2(tc) - gv);
    if (st < best) bd = tc;
    outColor = vec4(vec2(bd), g.xy * 8.0 * g.z);
})",
// 7 MotionRefine
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 pred = Predicted(p);
    vec2 gfull = GlobalFull(p), gl = gfull / (4.0 * level);
    bool useG = dot(gfull, gfull) > 1e-4;
    vec2 centre = useG ? gl : vec2(pred);
    float c[25];
    for (int j = 0; j < 25; j++) c[j] = LoadL(t0, p + ivec2(j % 5 - 2, j / 5 - 2));
    if (Contrast(c, 25) < 0.006) { outColor = vec4(useG ? gl : vec2(pred), gfull); return; }
    float best = 1e9;
    ivec2 bd = pred;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            ivec2 d = pred + ivec2(dx, dy);
            float s = Sad5(c, p, d) + lambda * 25.0 * length(vec2(d) - centre);
            if (s < best) { best = s; bd = d; }
        }
    ivec2 q = p / 2, off = (p & 1) * 2 - 1;
    ivec2 cand[5] = ivec2[5](PredictedAt(q + ivec2(off.x, 0)), PredictedAt(q + ivec2(0, off.y)), PredictedAt(q + off),
                             Temporal(p), ivec2(round(gl)));
    for (int k = 0; k < 5; k++) {
        float s = Sad5(c, p, cand[k]) + lambda * 25.0 * (0.25 + length(vec2(cand[k]) - centre));
        if (s < best) { best = s; bd = cand[k]; }
    }
    float tie = dot(vec2(pred), vec2(pred)) <= 2.0 ? 25.0 * 0.002 : 0.0;
    float zero = Sad5(c, p, ivec2(0)) + (useG ? lambda * 25.0 * length(centre) : 0.0);
    if (zero <= best + tie) bd = ivec2(0);
    outColor = vec4(vec2(bd), gfull);
})",
// 8 MotionFine (see the Vulkan version, shaders/fine.comp, for the reasoning)
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    ivec2 pred = Predicted(p);
    vec2 gfull = GlobalFull(p), gl = gfull / 4.0;
    bool useG = dot(gfull, gfull) > 1e-4;
    float c[9];
    for (int j = 0; j < 9; j++) c[j] = LoadL(t0, p + ivec2(j % 3 - 1, j / 3 - 1));
    float c25[25];
    for (int j = 0; j < 25; j++) c25[j] = j < 9 ? c[j] : 0.0;
    float con = Contrast(c25, 9);
    if (con < 0.006) { outColor = vec4(useG ? gl : vec2(pred), 0.0, 0.0); return; }   // .z 0: a stand-in
    float best = 1e9;
    ivec2 bd = pred;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            float s = Sad3(c, p, pred + ivec2(dx, dy)) + lambda * 9.0 * length(vec2(dx, dy));
            if (s < best) { best = s; bd = pred + ivec2(dx, dy); }
        }
    ivec2 q = p / 2, off = (p & 1) * 2 - 1;
    ivec2 cand[5] = ivec2[5](PredictedAt(q + ivec2(off.x, 0)), PredictedAt(q + ivec2(0, off.y)), PredictedAt(q + off),
                             Temporal(p), ivec2(round(gl)));
    for (int k = 0; k < 5; k++) {
        float s = Sad3(c, p, cand[k]) + lambda * 9.0 * (0.25 + length(vec2(cand[k] - pred)));
        if (s < best) { best = s; bd = cand[k]; }
    }
    float tie = dot(vec2(pred), vec2(pred)) <= 2.0 ? 9.0 * 0.002 : 0.0;
    float b0 = Sad3(c, p, bd);
    if (Sad3(c, p, ivec2(0)) <= b0 + tie) { bd = ivec2(0); b0 = Sad3(c, p, bd); }
    if (useG) {
        float good = 9.0 * con * 0.4;
        float sg = Sad3F(c, p, gl);
        if (sg + lambda * 9.0 * 0.25 < best && sg < b0 && sg < good) { outColor = vec4(gl, 1.0, 0.0); return; }
        if (length(vec2(bd) - gl) > 1.5 && b0 < good) {
            ivec2 m = ivec2(round(2.0 * gl - vec2(bd)));
            float sm = min(Sad3(c, p, m), min(min(Sad3(c, p, m + ivec2(1, 0)), Sad3(c, p, m - ivec2(1, 0))),
                                              min(Sad3(c, p, m + ivec2(0, 1)), Sad3(c, p, m - ivec2(0, 1)))));
            ivec2 u = ivec2(round(normalize(vec2(bd) - gl) * 2.0));
            float sref = 0.5 * (Sad3(c, p, bd + u) + Sad3(c, p, bd - u));
            if (sm - b0 < 0.35 * max(sref - b0, 0.0) + 9.0 * 0.004) { outColor = vec4(gl, 1.0, 0.0); return; }
        }
    }
    if (b0 > 0.9 * 9.0 * con) { outColor = vec4(useG ? gl : vec2(0.0), 0.0, 0.0); return; }   // no real match: stand-in
    if (bd == ivec2(0)) { outColor = vec4(0.0, 0.0, 1.0, 0.0); return; }
    float xm = Sad3(c, p, bd + ivec2(-1, 0)), xp = Sad3(c, p, bd + ivec2(1, 0));
    float ym = Sad3(c, p, bd + ivec2(0, -1)), yp = Sad3(c, p, bd + ivec2(0, 1));
    vec2 sub = vec2(0.0);
    float dxn = xm - 2.0 * b0 + xp, dyn = ym - 2.0 * b0 + yp;
    if (dxn > 1e-4) sub.x = clamp(0.5 * (xm - xp) / dxn, -0.5, 0.5);
    if (dyn > 1e-4) sub.y = clamp(0.5 * (ym - yp) / dyn, -0.5, 0.5);
    outColor = vec4(vec2(bd) + sub, 1.0, 0.0);
})",
// 9 Median
R"(vec2 Med3(vec2 a, vec2 b, vec2 c) { return max(min(a, b), min(max(a, b), c)); }
vec4 LoadM4(ivec2 p) { return texelFetch(t0, clamp(p, ivec2(0), ivec2(srcSize) - 1), 0); }
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 me = LoadM4(p);
    if (me.z > 0.5) {   // a trusted vector: median of the 3x3 neighbourhood
        vec2 r0 = Med3(LoadM(p + ivec2(-1, -1)), LoadM(p + ivec2(0, -1)), LoadM(p + ivec2(1, -1)));
        vec2 r1 = Med3(LoadM(p + ivec2(-1, 0)), LoadM(p), LoadM(p + ivec2(1, 0)));
        vec2 r2 = Med3(LoadM(p + ivec2(-1, 1)), LoadM(p + ivec2(0, 1)), LoadM(p + ivec2(1, 1)));
        outColor = vec4(Med3(r0, r1, r2), 0.0, 0.0);
        return;
    }
    float xs[25], ys[25];   // a stand-in: the median of the trusted vectors within 2 texels, if enough
    int n = 0;
    for (int j = 0; j < 25; j++) {
        vec4 v = LoadM4(p + ivec2(j % 5 - 2, j / 5 - 2));
        if (v.z > 0.5) { xs[n] = v.x; ys[n] = v.y; n++; }
    }
    if (n < 4) { outColor = vec4(me.xy, 0.0, 0.0); return; }
    for (int i = 1; i < n; i++) {
        float kx = xs[i], ky = ys[i];
        int k = i - 1;
        while (k >= 0 && xs[k] > kx) { xs[k + 1] = xs[k]; k--; }
        xs[k + 1] = kx;
        k = i - 1;
        while (k >= 0 && ys[k] > ky) { ys[k + 1] = ys[k]; k--; }
        ys[k + 1] = ky;
    }
    outColor = vec4(xs[n / 2], ys[n / 2], 0.0, 0.0);
})",
// 10 Smooth
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec2 vc = LoadM(p), acc = vec2(0.0);
    float wsum = 0.0, wall = 0.0;
    for (int j = 0; j < 25; j++) {
        ivec2 o = ivec2(j % 5 - 2, j / 5 - 2);
        vec2 v = LoadM(p + o * 2), dv = v - vc;
        float ws = exp(-dot(vec2(o), vec2(o)) * 0.1);
        float w = exp(-dot(dv, dv) * 0.35) * ws;
        acc += v * w;
        wsum += w;
        wall += ws;
    }
    outColor = vec4(acc / wsum * smoothstep(0.3, 0.6, wsum / wall), 0.0, 0.0);   // a lone, disagreeing vector shrinks
})",
// 11 Steady
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec2 v = LoadM(p), vp = texelFetch(t1, p, 0).xy, dv = v - vp;
    outColor = vec4(dot(dv, dv) < 4.0 ? mix(vp, v, 0.6) : v, 0.0, 0.0);
})",
// 12 Dilate
R"(void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec2 best = LoadM(p);
    float bl = dot(best, best);
    for (int j = 0; j < 9; j++) {
        vec2 v = LoadM(p + ivec2(j % 3 - 1, j / 3 - 1));
        float l = dot(v, v);
        if (l > bl * 1.5) { best = v; bl = l; }
    }
    outColor = vec4(best, 0.0, 0.0);
})",
// 13 Composite: t0 this frame, t1 previous frame, t2 motion. Drawn into the window's rectangle of the overlay
// (vpOrigin: its corner in framebuffer pixels, dstSize: its size); premultiplied; only where the picture moves, and only
// pixels that really followed the motion (rain, particles and effects that move on their own stay sharp).
R"(float IGN(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float Follows(vec3 c, vec2 uv, vec2 back) {
    float e = length(c - texture(t1, uv - back).rgb);
    return 1.0 - smoothstep(0.07, 0.18, e);
}
void main() {
    vec2 local = gl_FragCoord.xy - vpOrigin;
    vec2 uv = vec2(local.x, dstSize.y - local.y) / dstSize;    // picture space: y down
    vec2 vf = texture(t2, uv).xy * 4.0;                        // this frame's motion, in picture pixels
    vec2 v = vf * amount;
    float len = length(v);
    if (len > maxLen) { v *= maxLen / len; len = maxLen; }
    if (len < 1.0) { outColor = vec4(0.0); return; }
    ivec2 ip = ivec2(uv * srcSize);
    vec3 c0 = texelFetch(t0, ip, 0).rgb;
    vec3 d = abs(c0 - texelFetch(t1, ip, 0).rgb);
    d = max(d, abs(texelFetch(t0, ip + ivec2(2, 0), 0).rgb - texelFetch(t1, ip + ivec2(2, 0), 0).rgb));
    d = max(d, abs(texelFetch(t0, ip - ivec2(2, 0), 0).rgb - texelFetch(t1, ip - ivec2(2, 0), 0).rgb));
    d = max(d, abs(texelFetch(t0, ip + ivec2(0, 2), 0).rgb - texelFetch(t1, ip + ivec2(0, 2), 0).rgb));
    d = max(d, abs(texelFetch(t0, ip - ivec2(0, 2), 0).rgb - texelFetch(t1, ip - ivec2(0, 2), 0).rgb));
    float moving = clamp(max(d.r, max(d.g, d.b)) * 25.0 - 0.1, 0.0, 1.0);
    float a = clamp((len - 1.0) * 0.5, 0.0, 1.0) * moving;
    if (a < 0.004) { outColor = vec4(0.0); return; }
    vec2 back = vf / srcSize, px = 1.0 / srcSize;
    float f = Follows(c0, uv, back);
    f = max(f, Follows(c0, uv, back + vec2(px.x, 0)));
    f = max(f, Follows(c0, uv, back - vec2(px.x, 0)));
    f = max(f, Follows(c0, uv, back + vec2(0, px.y)));
    f = max(f, Follows(c0, uv, back - vec2(0, px.y)));
    a *= f;
    if (a < 0.004) { outColor = vec4(0.0); return; }
    int n = clamp(int(ceil(len * 0.4)), 6, 24);   // jittered per pixel: 24 samples look smooth
    float jit = IGN(gl_FragCoord.xy + seed);
    vec3 acc = vec3(0.0);
    float wsum = 0.0;
    for (int i = 0; i < n; i++) {
        float t = (float(i) + jit) / float(n) - 0.5;
        vec2 q = uv + v * t / srcSize;
        vec3 c = texture(t0, q).rgb;
        float w = Follows(c, q, back) + 0.02;
        acc += c * w;
        wsum += w;
    }
    a *= smoothstep(0.15, 0.5, wsum / float(n));
    if (a < 0.004) { outColor = vec4(0.0); return; }
    outColor = vec4(acc / wsum * a, a);
})",
};
enum { P_LUMA_COLOR, P_LUMA_DOWN, P_LUMA_SOFT, P_GLOBAL, P_GLOBAL_FIT, P_GLOBAL_PICK, P_COARSE, P_REFINE, P_FINE, P_MEDIAN, P_SMOOTH,
       P_STEADY, P_DILATE, P_COMPOSITE, P_COUNT };

// ---------------------------------------------------------------- GPU processing

struct Tex { GLuint t = 0; int w = 0, h = 0; };
#define LEVELS 4
static_assert(sizeof(kFs) / sizeof(kFs[0]) == P_COUNT, "one fragment shader per pass");

struct Gpu {
    bool ready = false;
    GLuint prog[P_COUNT] = {}, vao = 0, fbo = 0;
    int w = 0, h = 0;   // frame size
    Tex frame[2];       // this frame and the previous one (swapped)
    Tex luma[2][LEVELS], motion[LEVELS], med, smooth, fin[2], dil, soft[2], gfit, glob, gmv[2];
    int cur = 0, lumaIdx = 0, finIdx = 0;
    bool havePrev = false;
    unsigned frameNo = 0;
};
static Gpu g;

static GLuint Compile(GLenum type, const char* a, const char* b) {
    GLuint s = glCreateShader(type);
    const char* src[2] = {a, b};
    glShaderSource(s, b ? 2 : 1, src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        Log("shader error: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static bool InitPrograms() {
    GLuint vs = Compile(GL_VERTEX_SHADER, kVs, nullptr);
    if (!vs) return false;
    for (int i = 0; i < P_COUNT; i++) {
        GLuint fs = Compile(GL_FRAGMENT_SHADER, kCommon, kFs[i]);
        if (!fs) return false;
        GLuint p = glCreateProgram();
        glAttachShader(p, vs);
        glAttachShader(p, fs);
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        glDeleteShader(fs);
        if (!ok) { Log("link error in pass %d", i); return false; }
        glUseProgram(p);
        for (int k = 0; k < 4; k++) {
            char n[4] = {'t', (char)('0' + k), 0};
            glUniform1i(glGetUniformLocation(p, n), k);
        }
        g.prog[i] = p;
    }
    glDeleteShader(vs);
    glGenVertexArrays(1, &g.vao);
    glGenFramebuffers(1, &g.fbo);
    return true;
}

static void MakeTex(Tex& t, int w, int h, GLenum ifmt, GLenum fmt, GLenum type) {
    if (!t.t) glGenTextures(1, &t.t);
    glBindTexture(GL_TEXTURE_2D, t.t);
    glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, fmt, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    t.w = w;
    t.h = h;
}

static void SetupSize(int w, int h) {
    g.w = w;
    g.h = h;
    for (auto& f : g.frame) MakeTex(f, w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
    int lw = (w + 3) / 4, lh = (h + 3) / 4;
    for (int l = 0; l < LEVELS; l++) {
        MakeTex(g.luma[0][l], lw, lh, GL_R16F, GL_RED, GL_HALF_FLOAT);
        MakeTex(g.luma[1][l], lw, lh, GL_R16F, GL_RED, GL_HALF_FLOAT);
        MakeTex(g.motion[l], lw, lh, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);   // .zw: the camera's overall motion
        lw = (lw + 1) / 2;
        lh = (lh + 1) / 2;
    }
    int mw = g.motion[0].w, mh = g.motion[0].h;
    for (Tex* t : {&g.med, &g.smooth, &g.fin[0], &g.fin[1], &g.dil}) MakeTex(*t, mw, mh, GL_RG16F, GL_RG, GL_HALF_FLOAT);
    for (Tex* t : {&g.soft[0], &g.soft[1]}) MakeTex(*t, g.luma[0][1].w, g.luma[0][1].h, GL_R16F, GL_RED, GL_HALF_FLOAT);
    MakeTex(g.glob, 25 * 4, 25 * 3, GL_R32F, GL_RED, GL_FLOAT);   // the camera's motion in 4 x 3 zones
    MakeTex(g.gfit, 4, 3, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
    for (Tex* t : {&g.gmv[0], &g.gmv[1]}) MakeTex(*t, 4, 3, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
    std::vector<uint16_t> zero((size_t)mw * mh * 2, 0);
    for (Tex* t : {&g.fin[0], &g.fin[1]}) {
        glBindTexture(GL_TEXTURE_2D, t->t);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, mw, mh, GL_RG, GL_HALF_FLOAT, zero.data());
    }
    for (Tex* t : {&g.gmv[0], &g.gmv[1]}) {
        glBindTexture(GL_TEXTURE_2D, t->t);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 3, GL_RGBA, GL_HALF_FLOAT, zero.data());
    }
    g.havePrev = false;
    Log("processing %dx%d (motion field %dx%d)", w, h, mw, mh);
}

static void Uniforms(GLuint p, float sw, float sh, float dw, float dh, float level, float vx = 0, float vy = 0) {
    glUseProgram(p);
    glUniform2f(glGetUniformLocation(p, "srcSize"), sw, sh);
    glUniform2f(glGetUniformLocation(p, "dstSize"), dw, dh);
    glUniform2f(glGetUniformLocation(p, "vpOrigin"), vx, vy);
    glUniform1f(glGetUniformLocation(p, "amount"), g_amountPct / 100.0f);
    glUniform1f(glGetUniformLocation(p, "maxLen"), (float)g_maxBlurPx);
    glUniform1f(glGetUniformLocation(p, "lambda"), 0.004f);
    glUniform1f(glGetUniformLocation(p, "seed"), (float)(g.frameNo % 64) * 7.31f);
    glUniform1f(glGetUniformLocation(p, "level"), level);
}

static void Bind(Tex* a, Tex* b, Tex* c, Tex* d) {
    Tex* t[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, t[i] ? t[i]->t : 0);
    }
}

static void Pass(Tex& dst, int prog, Tex* a, Tex* b = nullptr, Tex* c = nullptr, Tex* d = nullptr, float level = 1) {
    glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst.t, 0);
    glViewport(0, 0, dst.w, dst.h);
    Uniforms(g.prog[prog], (float)a->w, (float)a->h, (float)dst.w, (float)dst.h, level);
    Bind(a, b, c, d);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// ---------------------------------------------------------------- the active window (from the KWin script)

struct ActiveWin {
    std::string cls, output;
    double fx = 0, fy = 0, fw = 0, fh = 0, cx = 0, cy = 0, cw = 0, ch = 0, ox = 0, oy = 0, ow = 0, oh = 0;
    bool fullscreen = false, game = false;
};
static ActiveWin g_win;
static bool g_testWindow = false;   // testing without KWin: the game covers the whole first monitor

static Output* OutputByName(const std::string& n) {
    for (auto* o : g_outputs)
        if (o->name == n) return o;
    return g_outputs.empty() ? nullptr : g_outputs[0];
}

// ---------------------------------------------------------------- one frame

static void Present() {
    if (!g_ov.configured || g_ov.es == EGL_NO_SURFACE) return;
    eglMakeCurrent(g_egl, g_ov.es, g_ov.es, g_ctx);
    eglSwapInterval(g_egl, 0);   // never wait: the overlay follows the game's frames
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, g_ov.bw, g_ov.bh);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (g.havePrev && g_win.game && g_enabled) {
        // where the window is on the overlay: the rectangle whose shape matches the captured picture
        double sc = (double)g_ov.bw / (g_ov.lw ? g_ov.lw : 1);
        double rx = g_win.fx - g_win.ox, ry = g_win.fy - g_win.oy, rw = g_win.fw, rh = g_win.fh;
        double aspect = (double)g.w / g.h;
        if (g_win.cw > 0 && g_win.ch > 0 &&
            fabs(g_win.cw / g_win.ch - aspect) < fabs(g_win.fw / (g_win.fh > 0 ? g_win.fh : 1) - aspect)) {
            rx = g_win.cx - g_win.ox; ry = g_win.cy - g_win.oy; rw = g_win.cw; rh = g_win.ch;
        }
        if (g_testWindow) { rx = 0; ry = 0; rw = g_ov.lw; rh = g_ov.lh; }
        int vx = (int)lround(rx * sc), vw = (int)lround(rw * sc), vh = (int)lround(rh * sc);
        int vy = g_ov.bh - (int)lround(ry * sc) - vh;   // OpenGL counts from the bottom
        glViewport(vx, vy, vw, vh);
        Uniforms(g.prog[P_COMPOSITE], (float)g.w, (float)g.h, (float)vw, (float)vh, 1, (float)vx, (float)vy);
        Bind(&g.frame[g.cur], &g.frame[1 - g.cur], &g.dil, nullptr);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (g_dumpFrame && (int)g.frameNo == g_dumpFrame) {   // testing: the overlay's picture, to a file
        std::vector<uint8_t> px((size_t)g_ov.bw * g_ov.bh * 4);
        glReadPixels(0, 0, g_ov.bw, g_ov.bh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        std::string p = g_cfgDir + "/test-overlay.pam";
        FILE* f = fopen(p.c_str(), "wb");
        if (f) {
            fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", g_ov.bw, g_ov.bh);
            for (int y = g_ov.bh - 1; y >= 0; y--) fwrite(px.data() + (size_t)y * g_ov.bw * 4, 1, (size_t)g_ov.bw * 4, f);
            fclose(f);
            Log("test: overlay saved to %s", p.c_str());
        }
    }
    eglSwapBuffers(g_egl, g_ov.es);
    wl_display_flush(g_dpy);
}

static double g_lastFrame = 0;
static bool g_drawn = false;   // the overlay shows a blurred picture

static double NowSec() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// Overlay mode: when no new frame came for a moment (game paused, capture stalled), take the blurred picture away
// so it does not stay over the live game in the wrong place.
static gboolean ClearStale(gpointer) {
    if (!g_drawn || NowSec() - g_lastFrame < 0.06) return G_SOURCE_CONTINUE;
    g_drawn = false;
    bool keep = g.havePrev;
    g.havePrev = false;
    Present();   // draws nothing: transparent
    g.havePrev = keep;
    return G_SOURCE_CONTINUE;
}

// A new picture of the game: upload, estimate the motion, draw the blur.
static void OnFrame(void*, const uint8_t* data, int w, int h, int stride, int bgr, int cx, int cy, int cw, int ch) {
    if (!g.ready || !g_win.game || !g_enabled) return;
    if (cw <= 0 || ch <= 0 || cx + cw > w || cy + ch > h) { cx = 0; cy = 0; cw = w; ch = h; }
    eglMakeCurrent(g_egl, g_ov.es != EGL_NO_SURFACE ? g_ov.es : EGL_NO_SURFACE,
                   g_ov.es != EGL_NO_SURFACE ? g_ov.es : EGL_NO_SURFACE, g_ctx);
    if (cw != g.w || ch != g.h) SetupSize(cw, ch);
    g.cur = 1 - g.cur;
    glBindTexture(GL_TEXTURE_2D, g.frame[g.cur].t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride / 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cw, ch, bgr ? GL_BGRA : GL_RGBA, GL_UNSIGNED_BYTE,
                    data + (size_t)cy * stride + (size_t)cx * 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    g.frameNo++;
    glBindVertexArray(g.vao);
    glDisable(GL_BLEND);
    int L = g.lumaIdx, P = 1 - L;
    Pass(g.luma[L][0], P_LUMA_COLOR, &g.frame[g.cur]);
    for (int l = 1; l < LEVELS; l++) Pass(g.luma[L][l], P_LUMA_DOWN, &g.luma[L][l - 1]);
    Pass(g.soft[L], P_LUMA_SOFT, &g.luma[L][0]);
    if (g.havePrev) {
        Tex* last = &g.fin[1 - g.finIdx];
        // the camera's overall motion first: it guides the search, so repetitive textures do not tear into blocks
        Pass(g.glob, P_GLOBAL, &g.soft[L], &g.soft[P]);
        Pass(g.gmv[g.finIdx], P_GLOBAL_PICK, &g.glob, &g.gmv[1 - g.finIdx]);
        Pass(g.gfit, P_GLOBAL_FIT, &g.gmv[g.finIdx]);
        Pass(g.motion[LEVELS - 1], P_COARSE, &g.luma[L][LEVELS - 1], &g.luma[P][LEVELS - 1], &g.gfit, last,
             (float)(1 << (LEVELS - 1)));
        for (int l = LEVELS - 2; l >= 1; l--)
            Pass(g.motion[l], P_REFINE, &g.luma[L][l], &g.luma[P][l], &g.motion[l + 1], last, (float)(1 << l));
        Pass(g.motion[0], P_FINE, &g.luma[L][0], &g.luma[P][0], &g.motion[1], last, 1);
        Pass(g.med, P_MEDIAN, &g.motion[0]);
        Pass(g.smooth, P_SMOOTH, &g.med);
        Pass(g.fin[g.finIdx], P_STEADY, &g.smooth, last);
        Pass(g.dil, P_DILATE, &g.fin[g.finIdx]);
        g.finIdx = 1 - g.finIdx;
    }
    Present();
    g_lastFrame = NowSec();
    g_drawn = true;
    g.lumaIdx = P;
    g.havePrev = true;
    static int frames;
    static double since;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec * 1e-9;
    frames++;
    if (!since) since = now;
    if (now - since > 10) {
        Log("running: %.0f frames per second", frames / (now - since));
        frames = 0;
        since = now;
    }
}

// ---------------------------------------------------------------- capture: the ScreenCast portal

static GDBusConnection* g_bus;
static guint g_pwWatch;
static enum { CAP_NONE, CAP_ASKING, CAP_RUNNING, CAP_REFUSED } g_cap = CAP_NONE;
static std::string g_session;

static void OnPwState(void*, int state, const char* text) {
    Log("capture: %s", text ? text : "");
    if (state == 0 && g_cap == CAP_RUNNING) {   // the window closed or the stream ended: ask again next time
        g_cap = CAP_NONE;
        if (g_pwWatch) { g_source_remove(g_pwWatch); g_pwWatch = 0; }
        pwcap_close();
        if (!g_session.empty()) {
            g_dbus_connection_call(g_bus, "org.freedesktop.portal.Desktop", g_session.c_str(),
                                   "org.freedesktop.portal.Session", "Close", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE,
                                   -1, nullptr, nullptr, nullptr);
            g_session.clear();
        }
    }
}

static gboolean OnPwFd(gint, GIOCondition, gpointer) {
    pwcap_iterate();
    return G_SOURCE_CONTINUE;
}

static std::string RequestPath(const std::string& token) {
    std::string s = g_dbus_connection_get_unique_name(g_bus) + 1;   // ":1.42" -> "1_42"
    for (auto& c : s)
        if (c == '.') c = '_';
    return "/org/freedesktop/portal/desktop/request/" + s + "/" + token;
}

typedef void (*ResponseFn)(guint32 code, GVariant* results);
struct Pending { guint sub; ResponseFn fn; };

static void OnResponse(GDBusConnection* c, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* params, gpointer ud) {
    Pending* p = (Pending*)ud;
    guint32 code = 2;
    GVariant* results = nullptr;
    g_variant_get(params, "(u@a{sv})", &code, &results);
    g_dbus_connection_signal_unsubscribe(c, p->sub);
    ResponseFn fn = p->fn;
    delete p;
    fn(code, results);
    if (results) g_variant_unref(results);
}

// Calls a portal method that answers with a Response signal on a request object.
static bool PortalCall(const char* method, GVariant* args, const std::string& token, ResponseFn fn) {
    Pending* p = new Pending{0, fn};
    p->sub = g_dbus_connection_signal_subscribe(g_bus, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Request",
                                                "Response", RequestPath(token).c_str(), nullptr,
                                                G_DBUS_SIGNAL_FLAGS_NONE, OnResponse, p, nullptr);
    GError* err = nullptr;
    GVariant* r = g_dbus_connection_call_sync(g_bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                              "org.freedesktop.portal.ScreenCast", method, args, nullptr,
                                              G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &err);
    if (!r) {
        Log("portal %s failed: %s", method, err ? err->message : "?");
        if (err) g_error_free(err);
        g_dbus_connection_signal_unsubscribe(g_bus, p->sub);
        delete p;
        return false;
    }
    g_variant_unref(r);
    return true;
}

static std::string Token() {
    static int n;
    char b[48];
    snprintf(b, sizeof(b), "secretblox%d_%d", (int)getpid(), ++n);
    return b;
}

static void Fail(const char* why) {
    Log("capture not started: %s", why);
    g_cap = CAP_REFUSED;   // not asked again until Sober is activated again
}

static void OnStarted(guint32 code, GVariant* res) {
    if (code != 0) { Fail(code == 1 ? "permission refused" : "portal error"); return; }
    const gchar* tok = nullptr;
    if (g_variant_lookup(res, "restore_token", "&s", &tok) && tok) {
        g_restoreToken = tok;
        WriteFile(g_statePath, g_restoreToken + "\n");
    }
    GVariant* streams = g_variant_lookup_value(res, "streams", G_VARIANT_TYPE("a(ua{sv})"));
    if (!streams || g_variant_n_children(streams) < 1) { Fail("no stream"); if (streams) g_variant_unref(streams); return; }
    guint32 node = 0;
    GVariant* props = nullptr;
    g_variant_get_child(streams, 0, "(u@a{sv})", &node, &props);
    if (props) g_variant_unref(props);
    g_variant_unref(streams);
    GUnixFDList* fds = nullptr;
    GError* err = nullptr;
    GVariantBuilder opt;
    g_variant_builder_init(&opt, G_VARIANT_TYPE_VARDICT);
    GVariant* r = g_dbus_connection_call_with_unix_fd_list_sync(
        g_bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.ScreenCast",
        "OpenPipeWireRemote", g_variant_new("(oa{sv})", g_session.c_str(), &opt), G_VARIANT_TYPE("(h)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &fds, nullptr, &err);
    if (!r) { Fail(err ? err->message : "OpenPipeWireRemote"); if (err) g_error_free(err); return; }
    gint32 idx = 0;
    g_variant_get(r, "(h)", &idx);
    g_variant_unref(r);
    int fd = g_unix_fd_list_get(fds, idx, nullptr);
    g_object_unref(fds);
    int loopFd = pwcap_open(fd, node, OnFrame, OnPwState, nullptr);
    if (loopFd < 0) { Fail("PipeWire"); return; }
    g_pwWatch = g_unix_fd_add(loopFd, G_IO_IN, OnPwFd, nullptr);
    g_cap = CAP_RUNNING;
    Log("capture: receiving Sober's window (PipeWire node %u)", node);
}

static void OnSourcesSelected(guint32 code, GVariant*) {
    if (code != 0) { Fail("source selection"); return; }
    std::string tok = Token();
    GVariantBuilder opt;
    g_variant_builder_init(&opt, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opt, "{sv}", "handle_token", g_variant_new_string(tok.c_str()));
    if (!PortalCall("Start", g_variant_new("(osa{sv})", g_session.c_str(), "", &opt), tok, OnStarted)) Fail("Start");
}

static void OnSession(guint32 code, GVariant* res) {
    const gchar* h = nullptr;
    if (code != 0 || !g_variant_lookup(res, "session_handle", "&s", &h) || !h) { Fail("session"); return; }
    g_session = h;
    std::string tok = Token();
    GVariantBuilder opt;
    g_variant_builder_init(&opt, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opt, "{sv}", "handle_token", g_variant_new_string(tok.c_str()));
    g_variant_builder_add(&opt, "{sv}", "types", g_variant_new_uint32(2));         // a window
    g_variant_builder_add(&opt, "{sv}", "multiple", g_variant_new_boolean(FALSE));
    g_variant_builder_add(&opt, "{sv}", "cursor_mode", g_variant_new_uint32(1));   // without the pointer
    g_variant_builder_add(&opt, "{sv}", "persist_mode", g_variant_new_uint32(2));  // remembered by KDE
    if (!g_restoreToken.empty()) g_variant_builder_add(&opt, "{sv}", "restore_token", g_variant_new_string(g_restoreToken.c_str()));
    if (!PortalCall("SelectSources", g_variant_new("(oa{sv})", g_session.c_str(), &opt), tok, OnSourcesSelected))
        Fail("SelectSources");
}

static void StartCapture() {
    if (g_cap != CAP_NONE || !g_bus) return;
    if (g_testSource) return;
    g_cap = CAP_ASKING;
    Log("capture: asking the portal for Sober's window%s", g_restoreToken.empty() ? " (first time: choose Sober)" : "");
    std::string tok = Token(), st = Token();
    GVariantBuilder opt;
    g_variant_builder_init(&opt, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&opt, "{sv}", "handle_token", g_variant_new_string(tok.c_str()));
    g_variant_builder_add(&opt, "{sv}", "session_handle_token", g_variant_new_string(st.c_str()));
    if (!PortalCall("CreateSession", g_variant_new("(a{sv})", &opt), tok, OnSession)) Fail("CreateSession");
}

// ---------------------------------------------------------------- testing: a synthetic moving picture

static gboolean TestTick(gpointer) {
    // a smooth random texture (like scenery) scrolling 14 px per frame to the right, under a still "HUD" bar
    static std::vector<uint8_t> tex, img;
    const int w = 960, h = 540, tw = 4096;
    if (tex.empty()) {
        tex.resize((size_t)tw * h * 3);
        srand(7);
        auto grid = [](int gw, int gh) { std::vector<float> v((size_t)gw * gh); for (auto& x : v) x = rand() / (float)RAND_MAX; return v; };
        const int scales[3] = {64, 16, 4};
        std::vector<float> g[3][3];
        for (int c = 0; c < 3; c++)
            for (int k = 0; k < 3; k++) g[c][k] = grid(tw / scales[k] + 2, h / scales[k] + 2);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < tw; x++)
                for (int c = 0; c < 3; c++) {
                    float v = 0, amp = 0.6f;
                    for (int k = 0; k < 3; k++) {
                        int sc = scales[k], gw = tw / sc + 2;
                        float fx = (float)x / sc, fy = (float)y / sc;
                        int x0 = (int)fx, y0 = (int)fy;
                        float ax = fx - x0, ay = fy - y0;
                        const std::vector<float>& G = g[c][k];
                        float a = G[(size_t)y0 * gw + x0] * (1 - ax) + G[(size_t)y0 * gw + x0 + 1] * ax;
                        float b = G[(size_t)(y0 + 1) * gw + x0] * (1 - ax) + G[(size_t)(y0 + 1) * gw + x0 + 1] * ax;
                        v += amp * (a * (1 - ay) + b * ay);
                        amp *= 0.5f;
                    }
                    tex[((size_t)y * tw + x) * 3 + c] = (uint8_t)Clamp((int)((v - 0.35f) * 300), 0, 255);
                }
        img.resize((size_t)w * h * 4);
    }
    static int t;
    t++;
    int shift = (t * 14) % (tw - w);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* p = &img[((size_t)y * w + x) * 4];
            if (y < 60) { p[0] = 230; p[1] = 230; p[2] = 230; p[3] = 255; continue; }
            const uint8_t* q = &tex[((size_t)y * tw + (tw - w - shift + x)) * 3];
            p[0] = q[0]; p[1] = q[1]; p[2] = q[2]; p[3] = 255;
        }
    OnFrame(nullptr, img.data(), w, h, w * 4, 0, 0, 0, w, h);
    if (g_dumpFrame && t == g_dumpFrame) {   // testing: the game picture and the motion, to files
        FILE* f = fopen((g_cfgDir + "/test-frame.ppm").c_str(), "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", w, h);
            for (size_t i = 0; i < (size_t)w * h; i++) fwrite(&img[i * 4], 1, 3, f);
            fclose(f);
        }
        std::vector<float> m((size_t)g.dil.w * g.dil.h * 2);
        glBindFramebuffer(GL_FRAMEBUFFER, g.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g.dil.t, 0);
        glReadPixels(0, 0, g.dil.w, g.dil.h, GL_RG, GL_FLOAT, m.data());
        f = fopen((g_cfgDir + "/test-motion.bin").c_str(), "wb");
        if (f) { fwrite(&g.dil.w, 4, 1, f); fwrite(&g.dil.h, 4, 1, f); fwrite(m.data(), 4, m.size(), f); fclose(f); }
    }
    return G_SOURCE_CONTINUE;
}

// ---------------------------------------------------------------- the active window: from KWin

static void UpdateActive() {
    bool want = g_win.game && g_enabled;
    if (want) {
        Output* o = OutputByName(g_win.output);
        if (!g_ov.surf || g_ov.out != o) CreateOverlay(o);
        if (g_cap == CAP_NONE) StartCapture();
        if (g_cap == CAP_RUNNING) pwcap_set_active(1);
    } else {
        if (g_ov.surf) DestroyOverlay();
        if (g_cap == CAP_RUNNING) pwcap_set_active(0);
        if (g_cap == CAP_REFUSED && !g_win.game) g_cap = CAP_NONE;   // ask again next time Sober comes forward
        g.havePrev = false;
    }
}

// "class|fx|fy|fw|fh|cx|cy|cw|ch|output|ox|oy|ow|oh|fullscreen"
static void OnActive(const char* s) {
    std::vector<std::string> f;
    std::string cur;
    for (const char* p = s;; p++) {
        if (*p == '|' || !*p) { f.push_back(cur); cur.clear(); if (!*p) break; }
        else cur += *p;
    }
    if (f.size() < 15) { g_win = ActiveWin(); UpdateActive(); return; }
    ActiveWin w;
    w.cls = f[0];
    double* v[] = {&w.fx, &w.fy, &w.fw, &w.fh, &w.cx, &w.cy, &w.cw, &w.ch};
    for (int i = 0; i < 8; i++) *v[i] = atof(f[1 + i].c_str());
    w.output = f[9];
    w.ox = atof(f[10].c_str()); w.oy = atof(f[11].c_str()); w.ow = atof(f[12].c_str()); w.oh = atof(f[13].c_str());
    w.fullscreen = f[14] == "true";
    w.game = IsGame(w.cls);
    bool changed = w.game != g_win.game || w.cls != g_win.cls;
    g_win = w;
    if (changed) Log("active window: %s%s", w.cls.c_str(), w.game ? " (game: motion blur on)" : "");
    UpdateActive();
}

static const char* kKwinScript = R"JS(
// SecretBlox: tells SecretBlox which window is active and where it is
var P6 = typeof workspace.windowActivated !== "undefined";
var cur = null;
function rect(r) { return r ? [r.x, r.y, r.width, r.height].join("|") : "0|0|0|0"; }
function send(w) {
    var s = "";
    if (w) {
        var o = w.output, og = o ? o.geometry : workspace.clientArea(KWin.ScreenArea, w);
        var cg = w.clientGeometry ? w.clientGeometry : w.frameGeometry;
        s = [String(w.resourceClass), rect(w.frameGeometry), rect(cg), o ? String(o.name) : "", rect(og),
             w.fullScreen ? "true" : "false"].join("|");
    }
    callDBus("io.github.secretblox", "/", "io.github.secretblox", "Active", s);
}
function changed() { send(cur); }
function track(w) {
    if (cur) {
        try { cur.frameGeometryChanged.disconnect(changed); } catch (e) {}
        try { cur.fullScreenChanged.disconnect(changed); } catch (e) {}
    }
    cur = w;
    if (w) {
        try { w.frameGeometryChanged.connect(changed); } catch (e) {}
        try { w.fullScreenChanged.connect(changed); } catch (e) {}
    }
    send(w);
}
if (P6) { workspace.windowActivated.connect(track); track(workspace.activeWindow); }
else { workspace.clientActivated.connect(track); track(workspace.activeClient); }
)JS";

static GVariant* KwinCall(const char* path, const char* iface, const char* method, GVariant* args, const GVariantType* rt) {
    GError* err = nullptr;
    GVariant* r = g_dbus_connection_call_sync(g_bus, "org.kde.KWin", path, iface, method, args, rt,
                                              G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
    if (err) g_error_free(err);
    return r;
}

static bool LoadKwinScript() {
    std::string dir = std::string(getenv("HOME") ? getenv("HOME") : "") + "/.local/share/secretblox";
    MakeDirs(dir);
    std::string path = dir + "/secretblox-kwin.js";
    WriteFile(path, kKwinScript);
    GVariant* r = KwinCall("/Scripting", "org.kde.kwin.Scripting", "unloadScript", g_variant_new("(s)", "secretblox"), nullptr);
    if (r) g_variant_unref(r);
    r = KwinCall("/Scripting", "org.kde.kwin.Scripting", "loadScript", g_variant_new("(ss)", path.c_str(), "secretblox"),
                 G_VARIANT_TYPE("(i)"));
    if (!r) { Log("KWin script: KWin not reachable (not on KDE Plasma?)"); return false; }
    gint32 id = -1;
    g_variant_get(r, "(i)", &id);
    g_variant_unref(r);
    char p6[64], p5[64];
    snprintf(p6, sizeof(p6), "/Scripting/Script%d", id);
    snprintf(p5, sizeof(p5), "/%d", id);
    r = KwinCall(p6, "org.kde.kwin.Script", "run", nullptr, nullptr);              // Plasma 6
    if (!r) r = KwinCall(p5, "org.kde.kwin.Script", "run", nullptr, nullptr);       // Plasma 5
    if (!r) r = KwinCall("/Scripting", "org.kde.kwin.Scripting", "start", nullptr, nullptr);
    if (!r) { Log("KWin script %d loaded but not started", id); return false; }
    g_variant_unref(r);
    Log("KWin script started (%d)", id);
    return true;
}

static void UnloadKwinScript() {
    GVariant* r = KwinCall("/Scripting", "org.kde.kwin.Scripting", "unloadScript", g_variant_new("(s)", "secretblox"), nullptr);
    if (r) g_variant_unref(r);
}

// ---------------------------------------------------------------- vulkan mode: the layer inside Sober

static std::string Home() { const char* h = getenv("HOME"); return h ? h : ""; }
static std::string SoberData() { return Home() + "/.var/app/org.vinegarhq.Sober/data"; }
static std::string LayerDir() { return SoberData() + "/secretblox"; }
static std::string LayerManifest() { return SoberData() + "/vulkan/implicit_layer.d/secretblox.json"; }

// where install.sh put the layer (or next to this program, when run from the unpacked folder)
static std::string LayerSource() {
    std::string a = Home() + "/.local/share/secretblox/libsecretblox_vk.so";
    if (Exists(a)) return a;
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = 0;
        std::string d = exe;
        d = d.substr(0, d.rfind('/'));
        if (Exists(d + "/libsecretblox_vk.so")) return d + "/libsecretblox_vk.so";
    }
    return "";
}

static void WriteLayerSettings() {
    if (!Exists(LayerDir())) return;
    char b[160];
    snprintf(b, sizeof(b), "enabled=%d\nblur_amount=%d\nmax_blur_px=%d\n", (int)(g_enabled && !OverlayMode()), g_amountPct,
             g_maxBlurPx);
    WriteFile(LayerDir() + "/settings.ini", b);
}

static void RemoveLayer() {
    unlink(LayerManifest().c_str());
    unlink((LayerDir() + "/libsecretblox_vk.so").c_str());
    unlink((LayerDir() + "/settings.ini").c_str());
    unlink((LayerDir() + "/status").c_str());
    unlink((LayerDir() + "/layer.log").c_str());
    unlink((LayerDir() + "/dump-before.ppm").c_str());
    unlink((LayerDir() + "/dump-after.ppm").c_str());
    rmdir(LayerDir().c_str());
}

// Keeps the layer installed in Sober (vulkan mode) or removed (overlay mode). Sober loads it the next time it starts.
static void EnsureLayer() {
    if (OverlayMode()) {
        if (Exists(LayerManifest())) { unlink(LayerManifest().c_str()); Log("layer: removed (overlay mode)"); }
        return;
    }
    std::string src = LayerSource();
    if (src.empty()) { Log("layer: libsecretblox_vk.so not found (run install.sh again)"); return; }
    MakeDirs(LayerDir());
    MakeDirs(SoberData() + "/vulkan/implicit_layer.d");
    std::string so = LayerDir() + "/libsecretblox_vk.so", a, b;
    ReadFile(src, a);
    if (!ReadFile(so, b) || a != b) {
        if (WriteFile(so, a)) { chmod(so.c_str(), 0755); Log("layer: installed in Sober (%zu bytes)", a.size()); }
        else Log("layer: cannot write %s", so.c_str());
    }
    std::string m =
        "{\n"
        "  \"file_format_version\": \"1.1.2\",\n"
        "  \"layer\": {\n"
        "    \"name\": \"VK_LAYER_SECRETBLOX_motion_blur\",\n"
        "    \"type\": \"GLOBAL\",\n"
        "    \"library_path\": \"" + so + "\",\n"
        "    \"api_version\": \"1.3.0\",\n"
        "    \"implementation_version\": \"14\",\n"
        "    \"description\": \"SecretBlox motion blur for Roblox (Sober)\",\n"
        "    \"functions\": {\"vkNegotiateLoaderLayerInterfaceVersion\": \"vkNegotiateLoaderLayerInterfaceVersion\"},\n"
        "    \"disable_environment\": {\"SECRETBLOX_DISABLE\": \"1\"}\n"
        "  }\n"
        "}\n";
    std::string cur;
    if (!ReadFile(LayerManifest(), cur) || cur != m) WriteFile(LayerManifest(), m);
    WriteLayerSettings();
}

// what the layer reports (it rewrites the status file every 2 seconds while Sober draws)
static std::string LayerState(std::string* size) {
    std::string st, p = LayerDir() + "/status";
    struct stat sb;
    if (stat(p.c_str(), &sb) != 0 || time(nullptr) - sb.st_mtime > 6 || !ReadFile(p, st)) return "";
    // "state WxH pid" (not sscanf: with new glibc headers it needs glibc 2.38)
    size_t sp = st.find(' ');
    std::string state = st.substr(0, sp);
    if (size && sp != std::string::npos) *size = st.substr(sp + 1, st.find(' ', sp + 1) - sp - 1);
    while (!state.empty() && (state.back() == '\n' || state.back() == '\r')) state.pop_back();
    return state;
}

static bool SoberRunning() {
    GDir* d = g_dir_open("/proc", 0, nullptr);
    if (!d) return false;
    bool found = false;
    while (const char* n = g_dir_read_name(d)) {
        if (n[0] < '0' || n[0] > '9') continue;
        std::string c;
        if (ReadFile(std::string("/proc/") + n + "/comm", c) && (c == "sober\n" || c == "sober")) { found = true; break; }
    }
    g_dir_close(d);
    return found;
}

static void Notify(const char* body);

// Every few seconds in vulkan mode: if Sober runs but the layer never reports, say why (once per Sober session).
static gboolean WatchLayer(gpointer) {
    static int seen = 0;
    static bool warned = false;
    if (OverlayMode() || !g_enabled) return G_SOURCE_CONTINUE;
    if (!SoberRunning()) { seen = 0; warned = false; return G_SOURCE_CONTINUE; }
    if (!LayerState(nullptr).empty()) { seen = 0; return G_SOURCE_CONTINUE; }
    if (++seen < 6 || warned) return G_SOURCE_CONTINUE;   // ~30 s after Sober started
    warned = true;
    std::string cfg;
    ReadFile(Home() + "/.var/app/org.vinegarhq.Sober/config/sober/config.json", cfg);
    size_t p = cfg.find("\"use_opengl\"");
    bool gl = p != std::string::npos && cfg.find("true", p) < cfg.find_first_of(",}", p);
    Log("layer: Sober runs but the layer does not report (%s)", gl ? "Sober uses OpenGL" : "not loaded");
    Notify(gl ? TR("Sober usa OpenGL: il motion blur di SecretBlox funziona con Vulkan. Togli \"use_opengl\": true "
                   "dalla configurazione di Sober, oppure usa: secretblox --mode overlay",
                   "Sober is using OpenGL: SecretBlox's motion blur works with Vulkan. Remove \"use_opengl\": true from "
                   "Sober's config, or use: secretblox --mode overlay")
              : TR("Il motion blur non è partito in Sober. Chiudi e riapri Sober; se non va, guarda "
                   "~/.var/app/org.vinegarhq.Sober/data/secretblox/layer.log",
                   "The motion blur did not start in Sober. Close and reopen Sober; if it still fails, see "
                   "~/.var/app/org.vinegarhq.Sober/data/secretblox/layer.log"));
    return G_SOURCE_CONTINUE;
}

// ---------------------------------------------------------------- D-Bus service

static GMainLoop* g_loopMain;
static const char* kIntro = R"(<node><interface name='io.github.secretblox'>
  <method name='Active'><arg type='s' name='info' direction='in'/></method>
  <method name='Reload'/>
  <method name='Quit'/>
  <method name='Status'><arg type='s' name='text' direction='out'/></method>
</interface></node>)";

static void OnMethod(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method, GVariant* params,
                     GDBusMethodInvocation* inv, gpointer) {
    if (!strcmp(method, "Active")) {
        const gchar* s = "";
        g_variant_get(params, "(&s)", &s);
        OnActive(s);
        g_dbus_method_invocation_return_value(inv, nullptr);
    } else if (!strcmp(method, "Reload")) {
        std::string oldMode = g_mode;
        LoadConfig();
        ApplyProfile();   // profile or extra options may have changed
        if (g_mode != oldMode) {
            Log("mode: %s", g_mode.c_str());
            if (!OverlayMode()) { g_win = ActiveWin(); UnloadKwinScript(); }
            else if (g_dpy && g.ready) LoadKwinScript();
        }
        EnsureLayer();
        WriteLayerSettings();
        UpdateActive();
        Log("settings reloaded: blur %s, length %d%%, profile %s", g_enabled ? "on" : "off", g_amountPct,
            ProfileName(g_profile));
        g_dbus_method_invocation_return_value(inv, nullptr);
    } else if (!strcmp(method, "Quit")) {
        g_dbus_method_invocation_return_value(inv, nullptr);
        g_main_loop_quit(g_loopMain);
    } else if (!strcmp(method, "Status")) {
        char b[768];
        std::string where;
        if (!OverlayMode()) {
            std::string sz, st = LayerState(&sz);
            where = st == "running" ? std::string(TR("attivo dentro Sober (", "working inside Sober (")) + sz + ")"
                    : st == "off" ? TR("spento", "off")
                    : st == "unsupported" ? TR("Sober usa un formato d'immagine non supportato", "Sober uses an unsupported picture format")
                    : st == "failed" ? TR("errore (vedi layer.log)", "error (see layer.log)")
                    : SoberRunning() ? TR("Sober è aperto ma il livello non risponde (riapri Sober)", "Sober is open but the layer does not answer (reopen Sober)")
                    : TR("in attesa di Sober", "waiting for Sober");
        } else {
            where = std::string(TR("finestra attiva: ", "active window: ")) + (g_win.cls.empty() ? "?" : g_win.cls) +
                    (g_win.game ? TR(" (gioco)", " (game)") : "") + TR(", cattura: ", ", capture: ") +
                    (g_cap == CAP_RUNNING ? TR("attiva", "running") : g_cap == CAP_ASKING ? TR("in attesa del permesso", "waiting for permission")
                     : g_cap == CAP_REFUSED ? TR("rifiutata", "refused") : TR("non ancora avviata", "not started yet"));
        }
        snprintf(b, sizeof(b), TR("SecretBlox %s (modalità %s)\nmotion blur: %s, scia %d%%\n%s\nprofilo: %s (consigliato: %s, scheda video: %s)",
                                  "SecretBlox %s (%s mode)\nmotion blur: %s, trail %d%%\n%s\nprofile: %s (recommended: %s, graphics: %s)"),
                 VERSION, g_mode.c_str(), g_enabled ? TR("acceso", "on") : TR("spento", "off"), g_amountPct, where.c_str(),
                 ProfileName(g_profile), ProfileName(g_tier), g_gpuName.c_str());
        std::string text = b;
        if (g_upd.build > SB_BUILD)
            text += std::string(TR("\nnuova versione: ", "\nnew version: ")) + g_upd.version +
                    TR(" (secretblox --update)", " (secretblox --update)");
        g_dbus_method_invocation_return_value(inv, g_variant_new("(s)", text.c_str()));
    }
}

static const GDBusInterfaceVTable kVt = {OnMethod, nullptr, nullptr, {}};

static gboolean OnWayland(gint, GIOCondition cond, gpointer) {
    if (cond & (G_IO_ERR | G_IO_HUP)) { g_main_loop_quit(g_loopMain); return G_SOURCE_REMOVE; }
    if (wl_display_dispatch(g_dpy) < 0) { g_main_loop_quit(g_loopMain); return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static gboolean OnSignal(gpointer) { g_main_loop_quit(g_loopMain); return G_SOURCE_REMOVE; }

// ---------------------------------------------------------------- testing: a window that pretends to be Sober

static int FakeSober() {
    g_dpy = wl_display_connect(nullptr);
    if (!g_dpy) return 1;
    wl_registry* reg = wl_display_get_registry(g_dpy);
    wl_registry_add_listener(reg, &kRegL, nullptr);
    wl_display_roundtrip(g_dpy);
    if (!g_wm || !g_shm || !g_comp) return 1;
    wl_surface* s = wl_compositor_create_surface(g_comp);
    xdg_surface* xs = xdg_wm_base_get_xdg_surface(g_wm, s);
    static const xdg_surface_listener xsl = {[](void*, xdg_surface* x, uint32_t serial) { xdg_surface_ack_configure(x, serial); }};
    xdg_surface_add_listener(xs, &xsl, nullptr);
    xdg_toplevel* tl = xdg_surface_get_toplevel(xs);
    xdg_toplevel_set_app_id(tl, "org.vinegarhq.Sober");
    xdg_toplevel_set_title(tl, "Sober (finta, per la prova)");
    wl_surface_commit(s);
    wl_display_roundtrip(g_dpy);
    const int w = 800, h = 450;
    char name[] = "/secretblox-fake-XXXXXX";
    int fd = memfd_create("fake", 0);
    if (fd < 0 || ftruncate(fd, w * h * 4) < 0) return 1;
    uint32_t* px = (uint32_t*)mmap(nullptr, w * h * 4, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int i = 0; i < w * h; i++) px[i] = 0xFF305080;
    wl_shm_pool* pool = wl_shm_create_pool(g_shm, fd, w * h * 4);
    wl_buffer* buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
    wl_surface_attach(s, buf, 0, 0);
    wl_surface_commit(s);
    (void)name;
    while (wl_display_dispatch(g_dpy) >= 0) {}
    return 0;
}

// ---------------------------------------------------------------- updates
// Every 6 hours (and a minute after start) SecretBlox reads version.txt, published on GitHub next to the downloads.
// When its build number is higher it shows a notification once; "secretblox --update" (also in the app menu) downloads
// the new SecretBlox-Linux.zip, checks it against the SHA-256 in version.txt and runs its install.sh.
static const char kUpdInfoUrl[] = "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/version.txt";
static const char kUpdZipUrl[] = "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Linux.zip";

static std::string RunRead(const std::string& cmd) {
    std::string out;
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), p)) > 0 && out.size() < 65536) out.append(buf, n);
    pclose(p);
    return out;
}

static bool FetchUpdInfo(UpdInfo& u) {
    std::string t = RunRead(std::string("curl -fsSL --max-time 20 '") + kUpdInfoUrl + "' 2>/dev/null");
    size_t pos = 0;
    while (pos < t.size()) {
        size_t e = t.find('\n', pos);
        if (e == std::string::npos) e = t.size();
        std::string line = t.substr(pos, e - pos);
        pos = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "build") u.build = ToInt(v.c_str());
        else if (k == "version") u.version = v;
        else if (k == "linux_sha256") u.linuxSha = v;
    }
    return u.build > 0 && !u.version.empty();
}

static gboolean UpdateFound(gpointer data) {
    UpdInfo* u = (UpdInfo*)data;
    g_upd = *u;
    delete u;
    std::string seenPath = g_cfgDir + "/update-seen", seen;
    ReadFile(seenPath, seen);
    if (ToInt(seen.c_str()) != g_upd.build) {
        WriteFile(seenPath, std::to_string(g_upd.build) + "\n");
        std::string msg = std::string(TR("SecretBlox ", "SecretBlox ")) + g_upd.version +
                          TR(" è uscito. Per aggiornare: menu delle applicazioni, tasto destro su SecretBlox > Aggiorna "
                             "(oppure secretblox --update).",
                             " is out. To update: application menu, right-click SecretBlox > Update (or secretblox --update).");
        Notify(msg.c_str());
    }
    return G_SOURCE_REMOVE;
}

static gboolean CheckUpdate(gpointer) {
    if (!g_updCheck) return G_SOURCE_CONTINUE;
    std::thread([] {
        UpdInfo u;
        if (FetchUpdInfo(u)) {
            Log("update check: published build %d (%s), this is %d", u.build, u.version.c_str(), SB_BUILD);
            if (u.build > SB_BUILD) g_idle_add(UpdateFound, new UpdInfo(u));
        } else {
            Log("update check: no answer (offline, or curl missing?)");
        }
    }).detach();
    return G_SOURCE_CONTINUE;
}
static gboolean FirstUpdateCheck(gpointer) {
    CheckUpdate(nullptr);
    g_timeout_add_seconds(6 * 3600, CheckUpdate, nullptr);
    return G_SOURCE_REMOVE;
}

// "secretblox --update": download, check, install (install.sh replaces the program and starts it again)
static int SelfUpdate() {
    UpdInfo u;
    if (!FetchUpdInfo(u)) {
        printf("%s\n", TR("Non riesco a leggere la versione su GitHub (internet? curl?).", "Cannot read the version on GitHub (internet? curl?)."));
        Notify(TR("Aggiornamento non riuscito: niente internet o manca curl.", "Update failed: no internet, or curl is missing."));
        return 1;
    }
    if (u.build <= SB_BUILD) {
        printf(TR("Hai già l'ultima versione (%s).\n", "You already have the latest version (%s).\n"), VERSION);
        Notify(TR("SecretBlox è già aggiornato.", "SecretBlox is up to date."));
        return 0;
    }
    char dir[] = "/tmp/secretblox-update-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    std::string d = dir;
    printf(TR("Scarico SecretBlox %s...\n", "Downloading SecretBlox %s...\n"), u.version.c_str());
    fflush(stdout);
    std::string cmd = "cd '" + d + "' && curl -fsSL --max-time 300 -o s.zip '" + kUpdZipUrl + "'";
    bool ok = system(cmd.c_str()) == 0;
    if (ok && !u.linuxSha.empty()) {
        std::string sum = RunRead("sha256sum '" + d + "/s.zip'");
        ok = sum.compare(0, u.linuxSha.size(), u.linuxSha) == 0;
        if (!ok) printf("%s\n", TR("Il file scaricato non corrisponde: non lo installo.", "The downloaded file does not match: not installing it."));
    }
    if (ok) {
        cmd = "cd '" + d + "' && (unzip -q s.zip || bsdtar -xf s.zip || python3 -m zipfile -e s.zip .) >/dev/null 2>&1 && "
              "sh SecretBlox-Linux/install.sh";
        ok = system(cmd.c_str()) == 0;
    }
    if (system(("rm -rf '" + d + "'").c_str())) {}
    Notify(ok ? TR("SecretBlox aggiornato. Riapri Sober se è aperto.", "SecretBlox updated. Reopen Sober if it is open.")
              : TR("Aggiornamento non riuscito: riprova o scarica lo zip da GitHub.", "Update failed: try again or download the zip from GitHub."));
    return ok ? 0 : 1;
}

// ---------------------------------------------------------------- main

// A KDE notification (for the commands in the app menu, which have no window to answer in)
static void Notify(const char* body) {
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!bus) return;
    GVariantBuilder actions, hints;
    g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
    g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
    GVariant* r = g_dbus_connection_call_sync(bus, "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                              "org.freedesktop.Notifications", "Notify",
                                              g_variant_new("(susssasa{sv}i)", "SecretBlox", 0u, "secretblox", "SecretBlox",
                                                            body, &actions, &hints, 4000),
                                              nullptr, G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr);
    if (r) g_variant_unref(r);
    g_object_unref(bus);
}

static int SendCommand(const char* method, bool print) {
    GError* err = nullptr;
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
    if (!bus) return 1;
    GVariant* r = g_dbus_connection_call_sync(bus, BUS_NAME, "/", BUS_NAME, method, nullptr, nullptr,
                                              G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
    if (!r) {
        if (print) printf("%s\n", TR("SecretBlox non è in esecuzione.", "SecretBlox is not running."));
        if (err) g_error_free(err);
        return 1;
    }
    if (print && g_variant_is_of_type(r, G_VARIANT_TYPE("(s)"))) {
        const gchar* s;
        g_variant_get(r, "(&s)", &s);
        printf("%s\n", s);
        if (!isatty(1)) Notify(s);
    }
    g_variant_unref(r);
    return 0;
}

int main(int argc, char** argv) {
    const char* home = getenv("HOME");
    const char* xdgc = getenv("XDG_CONFIG_HOME");
    g_cfgDir = (xdgc && *xdgc ? std::string(xdgc) : std::string(home ? home : "") + "/.config") + "/secretblox";
    MakeDirs(g_cfgDir);
    g_cfgPath = g_cfgDir + "/config.ini";
    g_statePath = g_cfgDir + "/portal-token";
    bool firstRun = !Exists(g_cfgPath);
    LoadConfig();

    // commands for the running SecretBlox
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--fake-sober") return FakeSober();
        if (a == "--status") return SendCommand("Status", true);
        if (a == "--quit") return SendCommand("Quit", false);
        if (a == "--toggle" || a == "--on" || a == "--off") {
            g_enabled = a == "--on" ? true : a == "--off" ? false : !g_enabled;
            SaveConfig();
            const char* msg = g_enabled ? TR("Motion blur acceso", "Motion blur on") : TR("Motion blur spento", "Motion blur off");
            printf("%s.\n", msg);
            Notify(msg);
            if (SendCommand("Reload", false)) WriteLayerSettings();
            return 0;
        }
        if (a == "--amount" && i + 1 < argc) {
            g_amountPct = Clamp(ToInt(argv[i + 1]), 25, 400);
            SaveConfig();
            printf(TR("Lunghezza della scia: %d%%.\n", "Trail length: %d%%.\n"), g_amountPct);
            if (SendCommand("Reload", false)) WriteLayerSettings();
            return 0;
        }
        if (a == "--profile" && i + 1 < argc) {
            std::string p = argv[i + 1];
            g_profile = p == "max" ? 1 : p == "balanced" ? 2 : p == "performance" ? 3 : p == "none" ? 4 : 0;
            SaveConfig();
            printf(TR("Profilo: %s.\n", "Profile: %s.\n"), ProfileName(g_profile));
            Notify((std::string(TR("Profilo: ", "Profile: ")) + ProfileName(g_profile) +
                    TR(". Vale dal prossimo avvio di Sober.", ". It applies the next time Sober starts.")).c_str());
            if (SendCommand("Reload", false)) {   // not running: apply it here
                if (g_profile == 4) ApplySober(AdvAny() ? 4 : 0);
                else if (g_profile) ApplySober(g_profile);
                else printf("%s\n", TR("Il profilo automatico viene applicato al prossimo avvio di SecretBlox.",
                                        "The automatic profile is applied the next time SecretBlox starts."));
            }
            return 0;
        }
        if (a == "--restore") {
            g_profile = 4;
            g_adv = Advanced();   // the extra options go too
            SaveConfig();
            SendCommand("Reload", false);
            ApplySober(0);
            const char* msg = TR("FastFlag originali di Sober ripristinate.", "Sober's original FastFlags restored.");
            printf("%s\n", msg);
            Notify(msg);
            return 0;
        }
        if (a == "--mode" && i + 1 < argc) {
            g_mode = std::string(argv[i + 1]) == "overlay" ? "overlay" : "vulkan";
            SaveConfig();
            printf(TR("Modalità: %s.\n", "Mode: %s.\n"), g_mode.c_str());
            if (SendCommand("Reload", false)) EnsureLayer();
            if (!OverlayMode()) printf("%s\n", TR("Riapri Sober per attivare il motion blur.", "Reopen Sober to start the motion blur."));
            return 0;
        }
        if (a == "--language" && i + 1 < argc) {
            std::string l = argv[i + 1];
            g_language = LangFromCode(l) ? kLangCodes[LangFromCode(l)] : "auto";
            SaveConfig();
            PickLanguage();
            printf(TR("Lingua: %s.\n", "Language: %s.\n"), g_language.c_str());
            SendCommand("Reload", false);
            return 0;
        }
        if (a == "--update") return SelfUpdate();
        if (a == "--set" && i + 1 < argc) {   // name=value of an extra option (see the config file)
            std::string kv = argv[++i];
            size_t eq = kv.find('=');
            if (eq == std::string::npos) { printf("--set name=value\n"); return 1; }
            std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
            std::string cfg;
            ReadFile(g_cfgPath, cfg);
            cfg += "\n" + k + "=" + v + "\n";   // read last, so it wins; SaveConfig tidies the file
            WriteFile(g_cfgPath, cfg);
            LoadConfig();
            SaveConfig();
            printf(TR("Fatto: %s. Vale dalla prossima volta che apri Sober.\n", "Done: %s. It takes effect the next time you open Sober.\n"),
                   kv.c_str());
            if (SendCommand("Reload", false) != 0 && g_profile != 0) ApplyProfile();   // not running (auto waits for it)
            return 0;
        }
        if (a == "--install-layer") { EnsureLayer(); return 0; }
        if (a == "--remove-layer") { RemoveLayer(); return 0; }
        if (a == "--test-source") g_testSource = true;
        if (a == "--test-window") g_testWindow = true;
        if (a == "--dump" && i + 1 < argc) g_dumpFrame = ToInt(argv[++i]);
        if (a == "--help" || a == "-h") {
            printf(TR("SecretBlox %s per Linux (Sober)\n"
                      "  secretblox               avvia (di solito parte da solo)\n"
                      "  secretblox --toggle      accende o spegne il motion blur\n"
                      "  secretblox --amount N    lunghezza della scia (25-400, 200 = normale)\n"
                      "  secretblox --profile auto|max|balanced|performance|none\n"
                      "  secretblox --restore     rimette le FastFlag originali di Sober\n"
                      "  secretblox --mode vulkan|overlay   vulkan = dentro Sober (consigliato)\n"
                      "  secretblox --language auto|it|en|ro|es|es-MX|pt|pt-BR|fr|fr-CA\n"
                      "  secretblox --set nome=valore   altre opzioni di ottimizzazione (vedi config.ini)\n"
                      "  secretblox --update      scarica e installa la nuova versione\n"
                      "  secretblox --status      cosa sta facendo\n"
                      "  secretblox --quit        lo chiude\n",
                      "SecretBlox %s for Linux (Sober)\n"
                      "  secretblox               start (normally starts by itself)\n"
                      "  secretblox --toggle      motion blur on / off\n"
                      "  secretblox --amount N    trail length (25-400, 200 = normal)\n"
                      "  secretblox --profile auto|max|balanced|performance|none\n"
                      "  secretblox --restore     puts Sober's original FastFlags back\n"
                      "  secretblox --mode vulkan|overlay   vulkan = inside Sober (recommended)\n"
                      "  secretblox --language auto|it|en|ro|es|es-MX|pt|pt-BR|fr|fr-CA\n"
                      "  secretblox --set name=value   more optimization options (see config.ini)\n"
                      "  secretblox --update      downloads and installs the new version\n"
                      "  secretblox --status      what it is doing\n"
                      "  secretblox --quit        closes it\n"), VERSION);
            return 0;
        }
    }

    g_logPath = g_cfgDir + "/secretblox.log";
    Log("SecretBlox %s (Linux) start", VERSION);
    if (firstRun) SaveConfig();

    GError* err = nullptr;
    g_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &err);
    if (!g_bus) { Log("no D-Bus session"); return 1; }
    GVariant* own = g_dbus_connection_call_sync(g_bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                "org.freedesktop.DBus", "RequestName", g_variant_new("(su)", BUS_NAME, 4u),
                                                G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &err);
    guint32 ownRes = 0;
    if (own) { g_variant_get(own, "(u)", &ownRes); g_variant_unref(own); }
    if (ownRes != 1) { Log("already running"); printf("%s\n", TR("SecretBlox è già in esecuzione.", "SecretBlox is already running.")); return 0; }
    GDBusNodeInfo* node = g_dbus_node_info_new_for_xml(kIntro, nullptr);
    g_dbus_connection_register_object(g_bus, "/", node->interfaces[0], &kVt, nullptr, nullptr, nullptr);

    Log("mode: %s, language: %s", g_mode.c_str(), kLangCodes[g_lang]);
    EnsureLayer();

    // Wayland + OpenGL: needed for the overlay mode, and used in both modes to recognise the graphics card
    g_dpy = wl_display_connect(nullptr);
    if (g_dpy) {
        wl_registry* reg = wl_display_get_registry(g_dpy);
        wl_registry_add_listener(reg, &kRegL, nullptr);
        wl_display_roundtrip(g_dpy);
        wl_display_roundtrip(g_dpy);
        for (auto* o : g_outputs) Log("monitor %s, scale %d", o->name.c_str(), o->scale);
        if (InitEgl()) {
            DetectHardware();
            if (OverlayMode() && InitPrograms()) g.ready = true;
        }
    } else {
        Log("no Wayland session");
    }
    if (OverlayMode() && (!g_dpy || !g_comp || !g_layerShell || !g.ready))
        Log("overlay mode needs KDE Plasma on Wayland (layer-shell + OpenGL 3.3): no motion blur");
    if (firstRun || EffectiveProfile() != 4) ApplyProfile();

    g_loopMain = g_main_loop_new(nullptr, FALSE);
    if (g_dpy) g_unix_fd_add(wl_display_get_fd(g_dpy), (GIOCondition)(G_IO_IN | G_IO_ERR | G_IO_HUP), OnWayland, nullptr);
    g_unix_signal_add(SIGTERM, OnSignal, nullptr);
    g_unix_signal_add(SIGINT, OnSignal, nullptr);
    if (OverlayMode() && g.ready && g_layerShell) {
        if (g_testWindow) OnActive("org.vinegarhq.Sober|0|0|0|0|0|0|0|0||0|0|0|0|true");
        else LoadKwinScript();
        if (g_testSource) g_timeout_add(16, TestTick, nullptr);
    }
    g_timeout_add_seconds(5, WatchLayer, nullptr);
    g_timeout_add_seconds(60, FirstUpdateCheck, nullptr);
    g_timeout_add(50, ClearStale, nullptr);
    g_main_loop_run(g_loopMain);

    Log("quit");
    UnloadKwinScript();
    pwcap_close();
    DestroyOverlay();
    if (g_egl != EGL_NO_DISPLAY) eglTerminate(g_egl);
    if (g_dpy) wl_display_disconnect(g_dpy);
    return 0;
}
