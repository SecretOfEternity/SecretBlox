// SecretBlox per Mac: motion blur in gioco per Roblox (anche avviato da AppleBlox).
// App della barra dei menu: cattura la finestra di Roblox con ScreenCaptureKit, stima il movimento
// sulla GPU (Metal) e disegna sopra la finestra, in un pannello trasparente che non riceve clic,
// solo le parti che si muovono, sfocate lungo la direzione del movimento. HUD e parti ferme restano nitide.
// Non tocca Roblox: niente iniezioni, niente file modificati.

import Cocoa
import CoreMedia
import CoreVideo
import Metal
import QuartzCore
import ScreenCaptureKit
import ServiceManagement

let robloxBundleIDs: Set<String> = ["com.roblox.RobloxPlayer"]
let sbBuild = 26              // decides which version is newer (compared with version.txt on GitHub)
let sbVersion = "1.11.4 alpha"
let updInfoURL = URL(string: "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/version.txt")!
let updZipURL = URL(string: "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/SecretBlox-Mac.zip")!
let maxCaptureSide: CGFloat = 2560

// MARK: - Log

let logURL: URL = {
    let dir = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs")
    try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
    return dir.appendingPathComponent("SecretBlox.log")
}()

func log(_ s: String) {
    let f = DateFormatter()
    f.dateFormat = "HH:mm:ss"
    let line = "\(f.string(from: Date())) \(s)\n"
    if let h = try? FileHandle(forWritingTo: logURL) {
        h.seekToEndOfFile()
        h.write(line.data(using: .utf8)!)
        try? h.close()
    } else {
        try? line.data(using: .utf8)!.write(to: logURL)
    }
}

// MARK: - Settings

enum Settings {
    static let d = UserDefaults.standard
    static var enabled: Bool {
        get { d.object(forKey: "enabled") as? Bool ?? false }   // the blur is a beta: off until turned on
        set { d.set(newValue, forKey: "enabled") }
    }
    static var amount: Int {
        get { let v = d.integer(forKey: "amount"); return v == 0 ? 100 : v }
        set { d.set(newValue, forKey: "amount") }
    }
    /// "auto" (like macOS), or one of langCodes
    static var language: String {
        get { d.string(forKey: "language") ?? "auto" }
        set { d.set(newValue, forKey: "language") }
    }
}

/// The languages: every text is written in Italian and English in the code; the others look the English text up in
/// trText (lang.swift, written by i18n/make.py from i18n/strings.txt). A text not found there stays in English.
let langCodes = ["it", "en", "ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"]
let langNames = ["Italiano", "English", "Română", "Español (España)", "Español (México)", "Português (Portugal)",
                 "Português (Brasil)", "Français (France)", "Français (Canada)"]

/// "pt-BR", "es_419", "fr-CA", "ro" ... -> one of langCodes (nil: not one of ours)
func langFromCode(_ c: String) -> String? {
    let parts = c.replacingOccurrences(of: "_", with: "-").split(separator: "-").map(String.init)
    guard let l = parts.first?.lowercased() else { return nil }
    let region = parts.dropFirst().first(where: { $0.count == 2 || $0 == "419" })?.uppercased() ?? ""
    switch l {
    case "it", "en", "ro": return l
    case "es": return region.isEmpty || region == "ES" ? "es" : "es-MX"
    case "pt": return region == "BR" ? "pt-BR" : "pt"
    case "fr": return region == "CA" ? "fr-CA" : "fr"
    default: return nil
    }
}

var currentLang: String {
    if Settings.language != "auto", langCodes.contains(Settings.language) { return Settings.language }
    for p in Locale.preferredLanguages { if let l = langFromCode(p) { return l } }
    return "en"
}

/// The text in the chosen language (auto: the Mac's preferred language)
func T(_ it: String, _ en: String) -> String {
    let l = currentLang
    if l == "it" { return it }
    if l == "en" { return en }
    guard let row = trText[en], let col = ["ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"].firstIndex(of: l) else { return en }
    if let v = row[col] { return v }
    if col == 2 || col == 4 || col == 6, let v = row[col - 1] { return v }
    return en
}

// MARK: - Metal shaders (compiled at startup)

let shaderSource = """
#include <metal_stdlib>
using namespace metal;

#define BS 8
#define SR 6
#define SW (2 * SR + 1)

// Colour -> luma at a quarter of the size (exact 4x4 box with 4 bilinear taps)
kernel void downLuma(texture2d<float, access::sample> src [[texture(0)]],
                     texture2d<float, access::write> dst [[texture(1)]],
                     uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= dst.get_width() || gid.y >= dst.get_height()) return;
    constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
    float2 uv = (float2(gid) + 0.5) / float2(dst.get_width(), dst.get_height());
    float2 t = 1.0 / float2(src.get_width(), src.get_height());
    float3 c = src.sample(s, uv + t * float2(-1, -1)).rgb + src.sample(s, uv + t * float2(1, -1)).rgb +
               src.sample(s, uv + t * float2(-1, 1)).rgb + src.sample(s, uv + t * float2(1, 1)).rgb;
    dst.write(float4(dot(c * 0.25, float3(0.299, 0.587, 0.114)), 0, 0, 1), gid);
}

// The camera's overall motion (same maths as the Windows and Linux versions). Step 1: the quarter-size luma at 1/8,
// filtered properly (Gaussian, sigma 2 quarter-size pixels) so fine repeating detail (fences, bricks) cannot fold into
// a moire that moves at the wrong speed.
kernel void softLuma(texture2d<float, access::read> src [[texture(0)]],
                     texture2d<float, access::write> dst [[texture(1)]],
                     uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= dst.get_width() || gid.y >= dst.get_height()) return;
    int2 mx = int2(src.get_width(), src.get_height()) - 1;
    float s = 0, wsum = 0;
    for (int y = -4; y <= 5; y++)
        for (int x = -4; x <= 5; x++) {
            float2 o = float2(x, y) - 0.5;
            float w = exp(-dot(o, o) / 8.0);
            s += w * src.read(uint2(clamp(int2(gid) * 2 + int2(x, y), int2(0), mx))).r;
            wsum += w;
        }
    dst.write(float4(s / wsum, 0, 0, 1), gid);
}

// Step 2: the camera's motion in 4 x 3 zones (Roblox's camera turns around the character, so the motion differs from
// one part of the screen to another): for each zone and shift (dx, dy) in -12..12 at 1/8 size, the mean difference
// over the zone. 25 x 25 shifts per zone, zones side by side (100 x 75).
#define GRID_X 4
#define GRID_Y 3
kernel void globalSad(texture2d<float, access::read> cur [[texture(0)]],
                      texture2d<float, access::read> prev [[texture(1)]],
                      texture2d<float, access::write> dst [[texture(2)]],
                      uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= 25 * GRID_X || gid.y >= 25 * GRID_Y) return;
    int2 zone = int2(gid) / 25;
    int2 d = int2(gid) - zone * 25 - 12;
    int2 sz = int2(cur.get_width(), cur.get_height());
    int2 z0 = zone * sz / int2(GRID_X, GRID_Y), z1 = (zone + 1) * sz / int2(GRID_X, GRID_Y);
    int st = max(1, int(ceil(sqrt(float((z1.x - z0.x) * (z1.y - z0.y)) / 3000.0))));
    float s = 0, n = 0;
    for (int y = max(z0.y, d.y); y < min(z1.y, sz.y + d.y); y += st)
        for (int x = max(z0.x, d.x); x < min(z1.x, sz.x + d.x); x += st) {
            s += abs(cur.read(uint2(x, y)).r - prev.read(uint2(int2(x, y) - d)).r);
            n += 1;
        }
    dst.write(float4(n > 0 ? s / n : 0, 0, 0, 1), gid);
}

// Step 3, one thread per zone: its best shift (sub-pixel) and how sure it is (z). Ties go to the shift closest to the
// zone's motion in the last frame (gprev).
static float G(texture2d<float, access::read> t, int2 i) { return t.read(uint2(i)).r; }
kernel void globalPick(texture2d<float, access::read> sadAll [[texture(0)]],
                       texture2d<float, access::read> gprev [[texture(1)]],
                       texture2d<float, access::write> dst [[texture(2)]],
                       uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= uint(GRID_X) || gid.y >= uint(GRID_Y)) return;
    int2 zo = int2(gid) * 25;

    float b = 1e9;
    int2 bi = int2(12);
    for (int y = 0; y < 25; y++)
        for (int x = 0; x < 25; x++)
            if (G(sadAll, zo + int2(x, y)) < b) { b = G(sadAll, zo + int2(x, y)); bi = int2(x, y); }
    float mx = 0, my = 0;
    for (int k = 0; k < 25; k++) { mx += G(sadAll, zo + int2(k, bi.y)); my += G(sadAll, zo + int2(bi.x, k)); }
    mx /= 25.0;
    my /= 25.0;
    float tol = 0.05 * max(min(mx, my) - b, 0.0);
    float4 prev = gprev.read(gid);
    float2 ref = prev.z > 0.3 ? prev.xy : float2(0);
    float bestD = 1e9;
    int2 pick = bi;
    for (int y = 0; y < 25; y++)
        for (int x = 0; x < 25; x++) {
            float sv = G(sadAll, zo + int2(x, y));
            if (sv > b + tol) continue;
            float dd = length(float2(x - 12, y - 12) - ref) + sv / max(b + tol, 1e-6) * 1e-3;
            if (dd < bestD) { bestD = dd; pick = int2(x, y); }
        }
    bi = pick;
    float b0 = G(sadAll, zo + bi);
    float2 sub = float2(0);
    if (bi.x > 0 && bi.x < 24) {
        float l = G(sadAll, zo + bi - int2(1, 0)), r = G(sadAll, zo + bi + int2(1, 0)), dn = 2.0 * (max(l, r) - b0);
        if (dn > 1e-6) sub.x = clamp((l - r) / dn, -0.5, 0.5);
    }
    if (bi.y > 0 && bi.y < 24) {
        float u = G(sadAll, zo + bi - int2(0, 1)), w = G(sadAll, zo + bi + int2(0, 1)), dn = 2.0 * (max(u, w) - b0);
        if (dn > 1e-6) sub.y = clamp((u - w) / dn, -0.5, 0.5);
    }
    float cx = mx > 1e-5 ? (mx - b0) / mx : 0.0, cy = my > 1e-5 ? (my - b0) / my : 0.0;
    dst.write(float4(float2(bi - 12) + sub, saturate(min(cx, cy) * 2.5), 0), gid);
}

// Step 4: the zones' motions made into one smooth motion: a fit of shift + rotation + zoom + tilt through them (what a
// turning, moving camera does), robust to zones that got it wrong. A zone that agrees keeps its own motion (parallax),
// one that does not, or is unsure, takes the fit's.
static float Det3(float3 a, float3 b, float3 c) { return dot(a, cross(b, c)); }
kernel void globalFit(texture2d<float, access::read> zones [[texture(0)]],
                      texture2d<float, access::write> dst [[texture(1)]],
                      uint2 gid [[thread_position_in_grid]]) {
    if (gid.x > 0 || gid.y > 0) return;
    float2 v[GRID_X * GRID_Y], q[GRID_X * GRID_Y];
    float c[GRID_X * GRID_Y], w[GRID_X * GRID_Y];
    float csum = 0;
    for (int k = 0; k < GRID_X * GRID_Y; k++) {
        int2 z = int2(k % GRID_X, k / GRID_X);
        float4 t = zones.read(uint2(z));
        v[k] = t.xy; c[k] = t.z; w[k] = t.z;
        q[k] = (float2(z) + 0.5) / float2(GRID_X, GRID_Y) - 0.5;
        csum += t.z;
    }
    float3 ax = float3(0), ay = float3(0);
    bool fit = csum >= 2.0;
    for (int it = 0; it < 4 && fit; it++) {
        float3 m0 = 0, m1 = 0, m2 = 0, bx = 0, by = 0;
        for (int k = 0; k < GRID_X * GRID_Y; k++) {
            float3 f = float3(1.0, q[k]);
            m0 += w[k] * f.x * f; m1 += w[k] * f.y * f; m2 += w[k] * f.z * f;
            bx += w[k] * v[k].x * f; by += w[k] * v[k].y * f;
        }
        float dt = Det3(m0, m1, m2);
        if (abs(dt) < 1e-6) {
            if (m0.x < 1e-4) { fit = false; break; }
            ax = float3(bx.x / m0.x, 0, 0);
            ay = float3(by.x / m0.x, 0, 0);
        } else {
            ax = float3(Det3(bx, m1, m2), Det3(m0, bx, m2), Det3(m0, m1, bx)) / dt;
            ay = float3(Det3(by, m1, m2), Det3(m0, by, m2), Det3(m0, m1, by)) / dt;
        }
        for (int k = 0; k < GRID_X * GRID_Y; k++) {
            float3 f = float3(1.0, q[k]);
            float e = length(v[k] - float2(dot(ax, f), dot(ay, f))) / 1.5;
            w[k] = c[k] / (1.0 + e * e);
        }
    }
    float wsum = 0;
    for (int k = 0; k < GRID_X * GRID_Y; k++) wsum += w[k];
    for (int k = 0; k < GRID_X * GRID_Y; k++) {
        float4 o = float4(v[k], c[k], 0);
        if (fit) {
            float3 f = float3(1.0, q[k]);
            float2 mdl = float2(dot(ax, f), dot(ay, f));
            if (!(c[k] > 0.3 && length(v[k] - mdl) < 2.0)) o = float4(mdl, saturate(wsum / 4.0), 0);
        }
        dst.write(o, uint2(k % GRID_X, k / GRID_X));
    }
}

// the camera's motion at a spot of the screen (0..1 coordinates): interpolated between the zones' centres
static float4 GlobalAt(texture2d<float, access::read> t, float2 uv) {
    float2 f = clamp(uv * float2(GRID_X, GRID_Y) - 0.5, float2(0), float2(GRID_X - 1, GRID_Y - 1));
    int2 i = min(int2(f), int2(GRID_X - 2, GRID_Y - 2));
    float2 a = f - float2(i);
    return mix(mix(t.read(uint2(i)), t.read(uint2(i + int2(1, 0))), a.x),
               mix(t.read(uint2(i + int2(0, 1))), t.read(uint2(i + int2(1, 1))), a.x), a.y);
}

// mean difference of a block against the previous frame offset by d (whole and fractional quarter-size pixels)
static float BlockSad(thread const float* blk, texture2d<float, access::read> prev, int2 base, int2 d, int W, int H) {
    float sad = 0;
    for (int y = 0; y < BS; y++)
        for (int x = 0; x < BS; x++) {
            int2 p = clamp(base + int2(x + d.x, y + d.y), int2(0), int2(W - 1, H - 1));
            sad += abs(blk[y * BS + x] - prev.read(uint2(p)).r);
        }
    return sad / float(BS * BS);
}
static float BlockSadF(thread const float* blk, texture2d<float, access::read> prev, int2 base, float2 d, int W, int H) {
    float2 f = floor(d), a = d - f;
    int2 i = int2(f);
    float sad = 0;
    for (int y = 0; y < BS; y++)
        for (int x = 0; x < BS; x++) {
            int2 p = base + int2(x, y) + i;
            float v00 = prev.read(uint2(clamp(p, int2(0), int2(W - 1, H - 1)))).r;
            float v10 = prev.read(uint2(clamp(p + int2(1, 0), int2(0), int2(W - 1, H - 1)))).r;
            float v01 = prev.read(uint2(clamp(p + int2(0, 1), int2(0), int2(W - 1, H - 1)))).r;
            float v11 = prev.read(uint2(clamp(p + int2(1, 1), int2(0), int2(W - 1, H - 1)))).r;
            sad += abs(blk[y * BS + x] - mix(mix(v00, v10, a.x), mix(v01, v11, a.x), a.y));
        }
    return sad / float(BS * BS);
}

// Block matching: for each 8x8 block of the quarter-size luma, find where it was in the previous frame, searching
// around the camera's overall motion (g). Output: content motion in quarter-size pixels per frame (xy) and whether the
// block really matched (z: 1; 0 = a stand-in that the next pass replaces with what the matched blocks around say).
kernel void motion(texture2d<float, access::read> cur [[texture(0)]],
                   texture2d<float, access::read> prev [[texture(1)]],
                   texture2d<float, access::write> mv [[texture(2)]],
                   texture2d<float, access::read> hist [[texture(3)]],
                   texture2d<float, access::read> gmv [[texture(4)]],
                   uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= mv.get_width() || gid.y >= mv.get_height()) return;
    int W = int(cur.get_width()), H = int(cur.get_height());
    int2 base = int2(gid) * BS;
    float blk[BS * BS];
    float mean = 0;
    for (int y = 0; y < BS; y++)
        for (int x = 0; x < BS; x++) {
            int2 p = clamp(base + int2(x, y), int2(0), int2(W - 1, H - 1));
            float v = cur.read(uint2(p)).r;
            blk[y * BS + x] = v;
            mean += v;
        }
    mean /= float(BS * BS);
    float contrast = 0;
    for (int i = 0; i < BS * BS; i++) contrast += abs(blk[i] - mean);
    contrast /= float(BS * BS);
    // cur(p) ~ prev(p + d): the content moved by -d. The camera's motion as such an offset:
    float4 g = GlobalAt(gmv, (float2(base) + BS * 0.5) / float2(W, H));   // gmv: the zones' fit
    float2 gd = -g.xy * 2.0 * g.z;   // (found at 1/8 size)
    bool useG = dot(gd, gd) > 1e-4;
    if (contrast < 0.01) { mv.write(float4(-gd, 0, 0), gid); return; }

    // the previous vector of this block is a favoured candidate (steadier field)
    float2 h = -hist.read(gid).xy;
    int2 hc = int2(round(h));
    int2 gc = int2(round(gd));
    float sads[SW * SW];
    float best = 1e9;
    int2 bd = gc;
    for (int dy = -SR; dy <= SR; dy++)
        for (int dx = -SR; dx <= SR; dx++) {
            int2 d = gc + int2(dx, dy);
            float sad = BlockSad(blk, prev, base, d, W, H) + 0.0015 * (abs(float(d.x) - gd.x) + abs(float(d.y) - gd.y));
            if (d.x == hc.x && d.y == hc.y) sad -= 0.002;
            sads[(dy + SR) * SW + (dx + SR)] = sad;
            if (sad < best) { best = sad; bd = d; }
        }
    // standing still (the HUD, the character the camera follows), also when outside the window
    if (abs(gc.x) > SR || abs(gc.y) > SR) {
        float z = BlockSad(blk, prev, base, int2(0), W, H) + 0.0015 * (abs(gd.x) + abs(gd.y));
        if (z < best) { best = z; bd = int2(0); }
    }
    float b0 = BlockSad(blk, prev, base, bd, W, H);
    if (useG) {
        float good = contrast * 0.4;   // only a close match counts as one
        // the camera's motion itself, between pixels: a thin repeating detail only matches at its exact shift
        float sg = BlockSadF(blk, prev, base, gd, W, H);
        if (sg + 0.0015 * 0.25 < best && sg < b0 && sg < good) { mv.write(float4(-gd, 1, 0), gid); return; }
        // A repeating pattern (fence, bricks) also matches one period further away, and then just as well one period
        // the other way: if the mirror image of the guess around the camera's motion matches about as well, the
        // guess is a look-alike and the camera's motion is the real one.
        if (length(float2(bd) - gd) > 1.5 && b0 < good) {
            int2 m = int2(round(2.0 * gd - float2(bd)));
            float sm = min(BlockSad(blk, prev, base, m, W, H),
                           min(min(BlockSad(blk, prev, base, m + int2(1, 0), W, H), BlockSad(blk, prev, base, m - int2(1, 0), W, H)),
                               min(BlockSad(blk, prev, base, m + int2(0, 1), W, H), BlockSad(blk, prev, base, m - int2(0, 1), W, H))));
            int2 u = int2(round(normalize(float2(bd) - gd) * 2.0));
            float sref = 0.5 * (BlockSad(blk, prev, base, bd + u, W, H) + BlockSad(blk, prev, base, bd - u, W, H));
            if (sm - b0 < 0.35 * max(sref - b0, 0.0) + 0.004) { mv.write(float4(-gd, 1, 0), gid); return; }
        }
    }
    // no real match anywhere (smoke, sparks, rain, a flash): the guess is noise; a stand-in instead
    if (b0 > 0.9 * contrast) { mv.write(float4(useG ? -gd : float2(0), 0, 0), gid); return; }
    float2 sub = float2(0);
    int2 r = bd - gc;
    if (abs(r.x) <= SR && abs(r.y) <= SR) {
        if (abs(r.x) < SR) {
            float l = sads[(r.y + SR) * SW + (r.x - 1 + SR)], rr = sads[(r.y + SR) * SW + (r.x + 1 + SR)];
            float den = l - 2.0 * best + rr;
            if (den > 1e-6) sub.x = clamp(0.5 * (l - rr) / den, -0.5, 0.5);
        }
        if (abs(r.y) < SR) {
            float u = sads[(r.y - 1 + SR) * SW + (r.x + SR)], dd = sads[(r.y + 1 + SR) * SW + (r.x + SR)];
            float den = u - 2.0 * best + dd;
            if (den > 1e-6) sub.y = clamp(0.5 * (u - dd) / den, -0.5, 0.5);
        }
    }
    float2 d = float2(bd) + sub;
    mv.write(float4(-d.x, -d.y, 1, 0), gid);
}

// 3x3 median of the valid vectors, then a little temporal smoothing
kernel void smoothMV(texture2d<float, access::read> raw [[texture(0)]],
                     texture2d<float, access::read> hist [[texture(1)]],
                     texture2d<float, access::write> dst [[texture(2)]],
                     uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= dst.get_width() || gid.y >= dst.get_height()) return;
    int W = int(raw.get_width()), H = int(raw.get_height());
    float xs[9], ys[9];
    int n = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int2 p = clamp(int2(gid) + int2(dx, dy), int2(0), int2(W - 1, H - 1));
            float4 v = raw.read(uint2(p));
            if (v.z > 0.5) { xs[n] = v.x; ys[n] = v.y; n++; }
        }
    // too few matched blocks around: a stand-in keeps its own value (the camera's motion, or nothing), a lone match 0
    float4 me = raw.read(gid);
    float2 m = me.z > 0.5 ? float2(0) : me.xy;
    if (n >= 3) {
        for (int i = 1; i < n; i++) {
            float kx = xs[i]; int j = i - 1;
            while (j >= 0 && xs[j] > kx) { xs[j + 1] = xs[j]; j--; }
            xs[j + 1] = kx;
            float ky = ys[i]; j = i - 1;
            while (j >= 0 && ys[j] > ky) { ys[j + 1] = ys[j]; j--; }
            ys[j + 1] = ky;
        }
        m = float2(xs[n / 2], ys[n / 2]);
    }
    float2 h = hist.read(gid).xy;
    float2 r = (length(m - h) < 2.0) ? mix(m, h, 0.3) : m;
    dst.write(float4(r, 0, 1), gid);
}

struct VOut { float4 pos [[position]]; float2 uv; };

vertex VOut vsMain(uint vid [[vertex_id]]) {
    float2 p = float2(float((vid << 1) & 2), float(vid & 2));
    VOut o;
    o.pos = float4(p * 2.0 - 1.0, 0, 1);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}

struct Uniforms { float amount; float maxLen; float2 size; float fade; };

// How well colour c at uv matches where the motion says it came from in the previous frame (1 = it followed)
static float Follows(texture2d<float> prev, sampler s, float3 c, float2 uv, float2 back) {
    float e = length(c - prev.sample(s, uv - back).rgb);
    return 1.0 - smoothstep(0.07, 0.18, e);
}

// Draws only the moving pixels, blurred along their motion; everything else stays transparent. Only pixels that
// really followed the estimated motion are blurred and blended in: rain, particles and effects that move on their
// own stay sharp and are not smeared into the scene.
fragment float4 fsMain(VOut in [[stage_in]],
                       texture2d<float> cur [[texture(0)]],
                       texture2d<float> prev [[texture(1)]],
                       texture2d<float> mv [[texture(2)]],
                       constant Uniforms& u [[buffer(0)]]) {
    constexpr sampler s(coord::normalized, filter::linear, address::clamp_to_edge);
    float2 vf = mv.sample(s, in.uv).xy * 4.0;   // this frame's motion, in pixels
    float2 vel = vf * u.amount;
    float len = length(vel);
    if (len < 0.75) return float4(0);
    if (len > u.maxLen) { vel *= u.maxLen / len; len = u.maxLen; }
    float2 dir = vel / u.size;
    float mask = 0;
    for (int k = -1; k <= 1; k++) {
        float2 q = in.uv - dir * (0.5 * float(k));
        mask = max(mask, length(cur.sample(s, q).rgb - prev.sample(s, q).rgb));
    }
    float a = smoothstep(0.015, 0.06, mask) * smoothstep(0.75, 2.5, len) * u.fade;
    if (a <= 0.001) return float4(0);
    float3 c0 = cur.sample(s, in.uv).rgb;
    float2 back = vf / u.size, px = 1.0 / u.size;
    float f = Follows(prev, s, c0, in.uv, back);
    f = max(f, Follows(prev, s, c0, in.uv, back + float2(px.x, 0)));
    f = max(f, Follows(prev, s, c0, in.uv, back - float2(px.x, 0)));
    f = max(f, Follows(prev, s, c0, in.uv, back + float2(0, px.y)));
    f = max(f, Follows(prev, s, c0, in.uv, back - float2(0, px.y)));
    a *= f;
    if (a <= 0.001) return float4(0);
    const int N = 16;
    float3 acc = float3(0);
    float wsum = 0;
    for (int i = 0; i < N; i++) {
        float t = float(i) / float(N - 1) - 0.5;
        float2 q = in.uv - dir * t;
        float3 c = cur.sample(s, q).rgb;
        float w = Follows(prev, s, c, q, back) + 0.02;
        acc += c * w;
        wsum += w;
    }
    a *= smoothstep(0.15, 0.5, wsum / float(N));
    if (a <= 0.001) return float4(0);
    return float4(acc / wsum * a, a);
}
"""

struct Uniforms {
    var amount: Float
    var maxLen: Float
    var size: SIMD2<Float>
    var fade: Float
}

// MARK: - Renderer (used only on the capture queue)

final class Renderer {
    let device: MTLDevice
    let queue: MTLCommandQueue
    var cache: CVMetalTextureCache?
    let psoDown: MTLComputePipelineState
    let psoMotion: MTLComputePipelineState
    let psoSmooth: MTLComputePipelineState
    let psoSoft: MTLComputePipelineState
    let psoGSad: MTLComputePipelineState
    let psoGFit: MTLComputePipelineState
    let psoGPick: MTLComputePipelineState
    let psoDraw: MTLRenderPipelineState
    var lumaCur: MTLTexture?
    var lumaPrev: MTLTexture?
    var mvRaw: MTLTexture?
    var mvA: MTLTexture?
    var mvB: MTLTexture?
    var softCur: MTLTexture?    // 1/8-size smoothed luma for the camera's overall motion (swapped like the luma)
    var softPrev: MTLTexture?
    var glob: MTLTexture?       // the camera's motion in 4 x 3 zones: how well each of 25 x 25 shifts matches
    var gfit: MTLTexture?       // ... the zones' motions made into one smooth motion
    var gmvA: MTLTexture?       // the camera's motion: last frame's, this frame's
    var gmvB: MTLTexture?
    var colorPrev: MTLTexture?
    var texW = 0
    var texH = 0
    var hasPrev = false
    // The trail follows the camera's speed, not the frame rate: the motion between two pictures is scaled to the time
    // between them (a 1/120 s "shutter" at 100%), so the blur looks the same at any frame rate.
    var lastT: CFTimeInterval = 0
    var dtAvg: Double = 1.0 / 120
    // The blur is drawn over the game one picture late: at a low frame rate that gap gets big and a moving scene shows
    // a second, shifted copy (a "mirror" look), so below about 50 FPS the blur fades and below 30 it is off.
    var fade: Float = 1
    var lowFps: Float = 1   // 1 at 110 FPS or more ... 0.45 at 40 FPS
    var gameFps: Double { 1.0 / dtAvg }
    var testTarget: MTLTexture?   // self test: draw here instead of on screen
    var frames = 0
    var lastReport = Date()

    init?() {
        guard let dev = MTLCreateSystemDefaultDevice(), let q = dev.makeCommandQueue() else { return nil }
        device = dev
        queue = q
        do {
            let lib = try dev.makeLibrary(source: shaderSource, options: nil)
            psoDown = try dev.makeComputePipelineState(function: lib.makeFunction(name: "downLuma")!)
            psoMotion = try dev.makeComputePipelineState(function: lib.makeFunction(name: "motion")!)
            psoSmooth = try dev.makeComputePipelineState(function: lib.makeFunction(name: "smoothMV")!)
            psoSoft = try dev.makeComputePipelineState(function: lib.makeFunction(name: "softLuma")!)
            psoGSad = try dev.makeComputePipelineState(function: lib.makeFunction(name: "globalSad")!)
            psoGFit = try dev.makeComputePipelineState(function: lib.makeFunction(name: "globalFit")!)
            psoGPick = try dev.makeComputePipelineState(function: lib.makeFunction(name: "globalPick")!)
            let rd = MTLRenderPipelineDescriptor()
            rd.vertexFunction = lib.makeFunction(name: "vsMain")
            rd.fragmentFunction = lib.makeFunction(name: "fsMain")
            rd.colorAttachments[0].pixelFormat = .bgra8Unorm
            psoDraw = try dev.makeRenderPipelineState(descriptor: rd)
        } catch {
            log("Metal shaders: \(error)")
            return nil
        }
        CVMetalTextureCacheCreate(nil, nil, dev, nil, &cache)
        log("GPU: \(dev.name)")
    }

    func makeTex(_ fmt: MTLPixelFormat, _ w: Int, _ h: Int) -> MTLTexture? {
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: fmt, width: max(w, 1), height: max(h, 1), mipmapped: false)
        d.usage = [.shaderRead, .shaderWrite]
        d.storageMode = .private
        return device.makeTexture(descriptor: d)
    }

    // the zones' motions, starting at zero (no camera motion known yet)
    func makeZeroZones() -> MTLTexture? {
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba16Float, width: 4, height: 3, mipmapped: false)
        d.usage = [.shaderRead, .shaderWrite]
        d.storageMode = .managed
        guard let t = device.makeTexture(descriptor: d) else { return nil }
        var zero = [UInt16](repeating: 0, count: 4 * 4 * 3)
        t.replace(region: MTLRegionMake2D(0, 0, 4, 3), mipmapLevel: 0, withBytes: &zero, bytesPerRow: 4 * 8)
        return t
    }

    func ensure(_ w: Int, _ h: Int) {
        if w == texW && h == texH { return }
        texW = w
        texH = h
        let lw = (w + 3) / 4, lh = (h + 3) / 4
        let bw = (lw + 7) / 8, bh = (lh + 7) / 8
        lumaCur = makeTex(.r16Float, lw, lh)
        lumaPrev = makeTex(.r16Float, lw, lh)
        mvRaw = makeTex(.rgba16Float, bw, bh)
        mvA = makeTex(.rgba16Float, bw, bh)
        mvB = makeTex(.rgba16Float, bw, bh)
        colorPrev = makeTex(.bgra8Unorm, w, h)
        softCur = makeTex(.r16Float, (lw + 1) / 2, (lh + 1) / 2)
        softPrev = makeTex(.r16Float, (lw + 1) / 2, (lh + 1) / 2)
        glob = makeTex(.r32Float, 25 * 4, 25 * 3)
        gfit = makeTex(.rgba16Float, 4, 3)
        gmvA = makeZeroZones()
        gmvB = makeZeroZones()
        hasPrev = false
        log("capture \(w)x\(h), motion field \(bw)x\(bh)")
    }

    func dispatch(_ e: MTLComputeCommandEncoder, _ p: MTLComputePipelineState, _ w: Int, _ h: Int) {
        let tw = p.threadExecutionWidth
        let th = max(1, p.maxTotalThreadsPerThreadgroup / tw)
        e.setComputePipelineState(p)
        e.dispatchThreadgroups(MTLSize(width: (w + tw - 1) / tw, height: (h + th - 1) / th, depth: 1),
                               threadsPerThreadgroup: MTLSize(width: tw, height: th, depth: 1))
    }

    func process(_ pb: CVPixelBuffer, layer: CAMetalLayer, amountPct: Int) {
        guard let cache = cache else { return }
        let w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb)
        var cvTex: CVMetalTexture?
        guard CVMetalTextureCacheCreateTextureFromImage(nil, cache, pb, nil, .bgra8Unorm, w, h, 0, &cvTex) == kCVReturnSuccess,
              let cvt = cvTex, let cur = CVMetalTextureGetTexture(cvt) else { return }
        ensure(w, h)
        guard let lumaCur = lumaCur, let lumaPrev = lumaPrev, let mvRaw = mvRaw, let mvA = mvA, let mvB = mvB,
              let softCur = softCur, let softPrev = softPrev, let glob = glob, let gfit = gfit, let gmvA = gmvA, let gmvB = gmvB,
              let colorPrev = colorPrev, let cb = queue.makeCommandBuffer() else { return }
        let size = CGSize(width: w, height: h)
        if layer.device == nil { layer.device = device }
        if layer.drawableSize != size { layer.drawableSize = size }

        let tNow = CACurrentMediaTime()
        if hasPrev && lastT > 0 && testTarget == nil { dtAvg += (min(max(tNow - lastT, 1.0 / 500), 1.0 / 15) - dtAvg) * 0.2 }
        lastT = tNow
        if let enc = cb.makeComputeCommandEncoder() {
            enc.setTexture(cur, index: 0)
            enc.setTexture(lumaCur, index: 1)
            dispatch(enc, psoDown, lumaCur.width, lumaCur.height)
            enc.setTexture(lumaCur, index: 0)
            enc.setTexture(softCur, index: 1)
            dispatch(enc, psoSoft, softCur.width, softCur.height)
            if hasPrev {
                // the camera's overall motion first: it guides the search, so repetitive textures do not tear
                enc.setTexture(softCur, index: 0)
                enc.setTexture(softPrev, index: 1)
                enc.setTexture(glob, index: 2)
                dispatch(enc, psoGSad, 25 * 4, 25 * 3)
                enc.setTexture(glob, index: 0)
                enc.setTexture(gmvA, index: 1)
                enc.setTexture(gmvB, index: 2)
                dispatch(enc, psoGPick, 4, 3)
                enc.setTexture(gmvB, index: 0)
                enc.setTexture(gfit, index: 1)
                dispatch(enc, psoGFit, 1, 1)
                enc.setTexture(lumaCur, index: 0)
                enc.setTexture(lumaPrev, index: 1)
                enc.setTexture(mvRaw, index: 2)
                enc.setTexture(mvA, index: 3)
                enc.setTexture(gfit, index: 4)
                dispatch(enc, psoMotion, mvRaw.width, mvRaw.height)
                enc.setTexture(mvRaw, index: 0)
                enc.setTexture(mvA, index: 1)
                enc.setTexture(mvB, index: 2)
                dispatch(enc, psoSmooth, mvB.width, mvB.height)
            }
            enc.endEncoding()
        }

        let drawable = testTarget == nil && hasPrev ? layer.nextDrawable() : nil
        if hasPrev, let target = testTarget ?? drawable?.texture {
            let rp = MTLRenderPassDescriptor()
            rp.colorAttachments[0].texture = target
            rp.colorAttachments[0].loadAction = .clear
            rp.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 0)
            rp.colorAttachments[0].storeAction = .store
            if let re = cb.makeRenderCommandEncoder(descriptor: rp) {
                re.setRenderPipelineState(psoDraw)
                re.setFragmentTexture(cur, index: 0)
                re.setFragmentTexture(colorPrev, index: 1)
                re.setFragmentTexture(mvB, index: 2)
                let scale = Float(max(w, h)) / 1920.0
                let slow = Float(min(max((1.0 / dtAvg - 30.0) / 20.0, 0.0), 1.0))
                fade += (slow * slow * (3 - 2 * slow) - fade) * 0.15
                // The blur is drawn over the game a picture late: at 60 FPS that is long enough for a long trail to show
                // the late picture next to the new one, so below about 110 FPS the trails get shorter (at 60 FPS
                // "Normal" is about what "Light" is at 120).
                var q = Float(min(max((1.0 / dtAvg - 40.0) / 70.0, 0.0), 1.0))
                q = q * q * (3 - 2 * q)
                lowFps = testTarget == nil ? 0.45 + 0.55 * q : 1
                var u = Uniforms(amount: Float(amountPct) / 100.0 * Float(min(max((1.0 / 120) / dtAvg, 0.3), 2.0)) * lowFps,
                                 maxLen: 64.0 * max(scale, 0.5) * (0.5 + 0.5 * (lowFps - 0.45) / 0.55),
                                 size: SIMD2<Float>(Float(w), Float(h)), fade: testTarget == nil ? fade : 1)
                re.setFragmentBytes(&u, length: MemoryLayout<Uniforms>.stride, index: 0)
                re.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
                re.endEncoding()
            }
            if let drawable = drawable { cb.present(drawable) }
        }

        if let bl = cb.makeBlitCommandEncoder() {
            bl.copy(from: cur, to: colorPrev)
            bl.endEncoding()
        }
        cb.addCompletedHandler { _ in _ = cvt }
        cb.commit()

        if hasPrev {
            self.mvA = mvB
            self.mvB = mvA
            self.gmvA = gmvB
            self.gmvB = gmvA
        }
        self.lumaCur = lumaPrev
        self.lumaPrev = lumaCur
        self.softCur = softPrev
        self.softPrev = softCur
        hasPrev = true

        frames += 1
        let now = Date()
        if now.timeIntervalSince(lastReport) >= 30 {
            log("running: \(Int(Double(frames) / now.timeIntervalSince(lastReport))) frames per second")
            frames = 0
            lastReport = now
        }
    }

    func reset() { hasPrev = false }
}

// MARK: - Overlay window

final class OverlayWindow: NSWindow {
    init() {
        super.init(contentRect: NSRect(x: 0, y: 0, width: 100, height: 100), styleMask: [.borderless],
                   backing: .buffered, defer: false)
        isOpaque = false
        backgroundColor = .clear
        hasShadow = false
        ignoresMouseEvents = true
        level = .floating
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
        sharingType = .none
        isReleasedWhenClosed = false
        animationBehavior = .none
    }
    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }
}

final class MetalView: NSView {
    let metalLayer = CAMetalLayer()
    override init(frame: NSRect) {
        super.init(frame: frame)
        metalLayer.isOpaque = false
        metalLayer.pixelFormat = .bgra8Unorm
        metalLayer.framebufferOnly = true
        metalLayer.maximumDrawableCount = 3
        metalLayer.backgroundColor = CGColor(red: 0, green: 0, blue: 0, alpha: 0)
        layer = metalLayer
        wantsLayer = true
        autoresizingMask = [.width, .height]
    }
    required init?(coder: NSCoder) { fatalError("not used") }
}

// MARK: - App

final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate, SCStreamDelegate, SCStreamOutput {
    var statusItem: NSStatusItem!
    let menu = NSMenu()
    var overlay: OverlayWindow!
    var metalView: MetalView!
    var metalLayer: CAMetalLayer!
    var renderer: Renderer?
    var stream: SCStream?
    var streamWindowID: CGWindowID = 0
    var streamSize = CGSize.zero
    var starting = false
    var permissionOK = false
    var lastActive = Date.distantPast
    var statusText = T("In attesa di Roblox", "Waiting for Roblox")
    var timer: Timer?
    let captureQueue = DispatchQueue(label: "secretblox.capture", qos: .userInteractive)

    // shared with the capture queue
    let lock = NSLock()
    var sharedVisible = false
    var sharedAmount = 100
    var lastVisible = false // capture queue only

    func setShared(visible: Bool) {
        lock.lock()
        sharedVisible = visible
        sharedAmount = Settings.amount
        lock.unlock()
    }

    func applicationDidFinishLaunching(_ note: Notification) {
        log("SecretBlox \(sbVersion) started (macOS \(ProcessInfo.processInfo.operatingSystemVersionString))")
        let usedBefore = UserDefaults.standard.bool(forKey: "loginConfigured")   // set on the very first start
        renderer = Renderer()
        if renderer == nil { statusText = T("Errore: Metal non disponibile", "Error: Metal not available") }

        overlay = OverlayWindow()
        metalView = MetalView(frame: overlay.contentLayoutRect)
        metalLayer = metalView.metalLayer
        overlay.contentView = metalView

        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        if let button = statusItem.button {
            let img = (NSApp.applicationIconImage.copy() as? NSImage) ?? NSImage()
            img.size = NSSize(width: 18, height: 18)
            button.image = img
            button.toolTip = "SecretBlox (alpha)"
        }
        menu.delegate = self
        statusItem.menu = menu
        buildMenu()

        permissionOK = CGPreflightScreenCaptureAccess()
        if !permissionOK {
            CGRequestScreenCaptureAccess()
            if !UserDefaults.standard.bool(forKey: "explainedPermission") {
                UserDefaults.standard.set(true, forKey: "explainedPermission")
                explainPermission()
            }
        }
        if !UserDefaults.standard.bool(forKey: "loginConfigured") {
            UserDefaults.standard.set(true, forKey: "loginConfigured")
            setLogin(true)
        }

        timer = Timer.scheduledTimer(withTimeInterval: 0.25, repeats: true) { [weak self] _ in self?.tick() }
        RunLoop.main.add(timer!, forMode: .common)

        // new versions: 20 seconds after start, then every half hour (and when the menu or the window opens)
        DispatchQueue.main.asyncAfter(deadline: .now() + 20) { [weak self] in self?.checkUpdate() }
        updTimer = Timer.scheduledTimer(withTimeInterval: 30 * 60, repeats: true) { [weak self] _ in self?.checkUpdate() }

        // the window opens by itself the first time; later from the menu, or by opening the app again
        if !UserDefaults.standard.bool(forKey: "windowShown") {
            UserDefaults.standard.set(true, forKey: "windowShown")
            openWindow()
        }
        // just updated (not a new install): what is new, once
        if !usedBefore { Settings.d.set(sbBuild, forKey: "changesSeen") }
        else if Settings.d.integer(forKey: "changesSeen") < sbBuild { openChanges() }
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        openWindow()
        return true
    }

    // MARK: the window

    var settingsWindow: SettingsWindow?

    @objc func openWindow() {
        if settingsWindow == nil { settingsWindow = SettingsWindow(app: self) }
        settingsWindow?.show()
    }

    var changesWindow: ChangesWindow?

    @objc func openChanges() {
        if changesWindow == nil { changesWindow = ChangesWindow() }
        changesWindow?.show()
    }

    func languageChanged() {
        buildMenu()
        tick()
        if let w = settingsWindow, w.window.isVisible {   // built again in the new language, in the same place
            let origin = w.window.frame.origin
            w.window.close()
            settingsWindow = SettingsWindow(app: self)
            settingsWindow?.window.setFrameOrigin(origin)
            settingsWindow?.show()
        } else {
            settingsWindow = nil
        }
        if let c = changesWindow, c.window.isVisible {
            let origin = c.window.frame.origin
            c.window.close()
            changesWindow = ChangesWindow()
            changesWindow?.window.setFrameOrigin(origin)
            changesWindow?.show()
        } else {
            changesWindow = nil
        }
    }

    /// The motion blur's state, for the window: what it does, and whether the trail is shorter because of a low frame rate
    func statusLine() -> String {
        var t = statusText
        if Settings.enabled, overlay.isVisible, let r = renderer, r.lowFps < 0.95 {
            t += "\n" + String(format: T("Scia più corta: il gioco va a %d FPS (consigliati almeno 120).",
                                         "Shorter trail: the game runs at %d FPS (at least 120 recommended)."), Int(r.gameFps.rounded()))
        }
        return t
    }

    // MARK: updates
    // version.txt (published on GitHub next to the downloads) says the newest build; when it is newer than this one,
    // the menu gets "Update to X…" and a notice appears once. The update itself is the new zip, opened in the browser.

    var updTimer: Timer?
    var updVersion: String?   // newer version available
    var updNotes = ""         // what is new in it
    var lastUpdateCheck = Date.distantPast

    func checkUpdateSoon() {
        if Date().timeIntervalSince(lastUpdateCheck) > 120 { checkUpdate() }
    }

    func checkUpdate() {
        guard Settings.d.object(forKey: "updateCheck") as? Bool ?? true else { return }
        lastUpdateCheck = Date()
        var req = URLRequest(url: updInfoURL, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
        req.setValue("SecretBlox/\(sbBuild)", forHTTPHeaderField: "User-Agent")
        URLSession.shared.dataTask(with: req) { [weak self] data, resp, _ in
            guard let data = data, (resp as? HTTPURLResponse)?.statusCode == 200,
                  let text = String(data: data, encoding: .utf8) else {
                log("update check: no answer")
                return
            }
            var build = 0
            var version = "", notes = "", notesEn = ""
            // the notes in this language: es-MX, pt-BR and fr-CA use es, pt and fr; English when the language has none
            let mine = "notes_" + String(currentLang.prefix(2))
            for line in text.split(whereSeparator: { $0 == "\n" || $0 == "\r" }) {
                let kv = line.split(separator: "=", maxSplits: 1).map(String.init)
                if kv.count != 2 { continue }
                let v = kv[1].trimmingCharacters(in: .whitespaces)
                if kv[0] == "build" { build = Int(v) ?? 0 }
                if kv[0] == "version" { version = v }
                if kv[0] == mine { notes = v }
                if kv[0] == "notes_en" { notesEn = v }
            }
            if notes.isEmpty { notes = notesEn }
            log("update check: published build \(build) (\(version)), this is \(sbBuild)")
            guard build > sbBuild, !version.isEmpty else { return }
            DispatchQueue.main.async {
                guard let self = self else { return }
                self.updVersion = version
                self.updNotes = notes
                self.buildMenu()
                self.settingsWindow?.updateVersionLine()
                if Settings.d.integer(forKey: "updateSeen") != build {
                    Settings.d.set(build, forKey: "updateSeen")
                    self.announceUpdate(version)
                }
            }
        }.resume()
    }

    func announceUpdate(_ version: String) {
        NSApp.activate(ignoringOtherApps: true)
        let a = NSAlert()
        a.messageText = String(format: T("È uscito SecretBlox %@", "SecretBlox %@ is out"), version)
        a.informativeText = (updNotes.isEmpty ? "" : updNotes + "\n\n") + T("Scarico il nuovo zip? Poi apri l'app dentro lo zip e spostala in Applicazioni al posto della vecchia (chiudi prima SecretBlox dal menu).",
                              "Download the new zip? Then open the app inside it and move it to Applications in place of the old one (quit SecretBlox from its menu first).")
        a.addButton(withTitle: T("Scarica", "Download"))
        a.addButton(withTitle: T("Più tardi", "Later"))
        if a.runModal() == .alertFirstButtonReturn { NSWorkspace.shared.open(updZipURL) }
    }

    @objc func downloadUpdate() { NSWorkspace.shared.open(updZipURL) }

    @objc func toggleUpdateCheck() {
        let on = Settings.d.object(forKey: "updateCheck") as? Bool ?? true
        Settings.d.set(!on, forKey: "updateCheck")
        if !on { checkUpdate() }
    }

    // MARK: menu

    let comic = NSFont(name: "Comic Sans MS", size: 14) ?? NSFont.menuFont(ofSize: 14)
    let comicBold = NSFont(name: "Comic Sans MS Bold", size: 15) ?? NSFont.boldSystemFont(ofSize: 15)

    func item(_ title: String, _ action: Selector?, key: String = "", bold: Bool = false) -> NSMenuItem {
        let it = NSMenuItem(title: title, action: action, keyEquivalent: key)
        it.target = self
        it.attributedTitle = NSAttributedString(string: title, attributes: [.font: bold ? comicBold : comic])
        return it
    }

    func buildMenu() {
        menu.removeAllItems()
        let title = item("SecretBlox \(sbVersion)", nil, bold: true)
        title.isEnabled = false
        menu.addItem(title)
        let st = item(statusText, nil)
        st.isEnabled = false
        menu.addItem(st)
        menu.addItem(item(T("Apri SecretBlox", "Open SecretBlox"), #selector(openWindow), key: "o", bold: true))
        menu.addItem(item(T("Novità", "What's new"), #selector(openChanges)))
        if let v = updVersion {
            menu.addItem(item(String(format: T("Aggiorna a %@…", "Update to %@…"), v), #selector(downloadUpdate), bold: true))
        }
        menu.addItem(.separator())

        let on = item(T("Motion blur acceso (beta)", "Motion blur on (beta)"), #selector(toggleBlur), key: "b")
        on.state = Settings.enabled ? .on : .off
        menu.addItem(on)

        let amountItem = item(T("Intensità della scia", "Trail strength"), nil)
        let sub = NSMenu()
        for (name, value) in [(T("Leggera", "Light"), 50), (T("Normale", "Normal"), 100), (T("Forte", "Strong"), 175),
                              (T("Massima", "Maximum"), 300)] {
            let a = item(name, #selector(setAmount(_:)))
            a.tag = value
            a.state = Settings.amount == value ? .on : .off
            sub.addItem(a)
        }
        amountItem.submenu = sub
        menu.addItem(amountItem)

        if !permissionOK {
            menu.addItem(item(T("Apri il permesso Registrazione schermo…", "Open the Screen Recording permission…"),
                              #selector(openPermission)))
        }
        menu.addItem(.separator())
        let langItem = item(T("Lingua", "Language"), nil)
        let langSub = NSMenu()
        for (name, code) in [(T("Come il Mac", "Like the Mac"), "auto")] + Array(zip(langNames, langCodes)) {
            let l = item(name, #selector(setLanguage(_:)))
            l.representedObject = code
            l.state = Settings.language == code ? .on : .off
            langSub.addItem(l)
        }
        langItem.submenu = langSub
        let login = item(T("Avvia all'accesso", "Open at login"), #selector(toggleLogin))
        login.state = SMAppService.mainApp.status == .enabled ? .on : .off
        menu.addItem(login)
        let upd = item(T("Avvisami delle nuove versioni", "Tell me about new versions"), #selector(toggleUpdateCheck))
        upd.state = (Settings.d.object(forKey: "updateCheck") as? Bool ?? true) ? .on : .off
        menu.addItem(upd)
        menu.addItem(langItem)
        menu.addItem(item(T("Apri il diario (log)", "Open the log"), #selector(openLog)))
        menu.addItem(.separator())
        menu.addItem(item(T("Esci da SecretBlox", "Quit SecretBlox"), #selector(quit), key: "q"))
    }

    func menuWillOpen(_ menu: NSMenu) {
        permissionOK = permissionOK || CGPreflightScreenCaptureAccess()
        buildMenu()
        checkUpdateSoon()
    }

    @objc func toggleBlur() {
        Settings.enabled.toggle()
        log("motion blur \(Settings.enabled ? "on" : "off")")
        tick()
        settingsWindow?.blurCheck.state = Settings.enabled ? .on : .off
    }

    @objc func setAmount(_ sender: NSMenuItem) {
        Settings.amount = sender.tag
        setShared(visible: overlay.isVisible)
        settingsWindow?.slider.doubleValue = Double(sender.tag)
        settingsWindow?.amountLabel.stringValue = "\(sender.tag)%"
    }

    @objc func toggleLogin() { setLogin(SMAppService.mainApp.status != .enabled) }

    @objc func setLanguage(_ sender: NSMenuItem) {
        Settings.language = (sender.representedObject as? String) ?? "auto"
        languageChanged()
    }

    func setLogin(_ on: Bool) {
        do {
            if on { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
            log("open at login: \(on)")
        } catch {
            log("open at login (\(on)) failed: \(error)")
        }
    }

    @objc func openPermission() {
        CGRequestScreenCaptureAccess()
        if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture") {
            NSWorkspace.shared.open(url)
        }
    }

    @objc func openLog() { NSWorkspace.shared.open(logURL) }

    @objc func quit() {
        stopStream()
        NSApp.terminate(nil)
    }

    func explainPermission() {
        NSApp.activate(ignoringOtherApps: true)
        let a = NSAlert()
        a.messageText = T("SecretBlox ha bisogno di un permesso", "SecretBlox needs a permission")
        a.informativeText = T(
            "Per sfocare Roblox mentre ti muovi, SecretBlox deve poter vedere la finestra del gioco. " +
            "Non registra e non invia niente.\n\nIn Impostazioni di Sistema → Privacy e sicurezza → Registrazione schermo " +
            "(o \"Registrazione schermo e audio di sistema\") attiva SecretBlox. Se il Mac te lo chiede, esci e riapri SecretBlox.",
            "To blur Roblox while you move, SecretBlox has to see the game's window. It records and sends nothing.\n\n" +
            "In System Settings → Privacy & Security → Screen Recording (or \"Screen & System Audio Recording\") " +
            "turn on SecretBlox. If the Mac asks, quit and reopen SecretBlox.")
        a.addButton(withTitle: T("Apri Impostazioni", "Open Settings"))
        a.addButton(withTitle: T("Più tardi", "Later"))
        if a.runModal() == .alertFirstButtonReturn { openPermission() }
    }

    // MARK: tracking Roblox

    func tick() {
        guard renderer != nil else { return }
        let front = NSWorkspace.shared.frontmostApplication
        let isRoblox = robloxBundleIDs.contains(front?.bundleIdentifier ?? "")
        if !Settings.enabled || !isRoblox {
            hideOverlay()
            if stream != nil && Date().timeIntervalSince(lastActive) > 60 { stopStream() }
            statusText = Settings.enabled ? T("In attesa di Roblox", "Waiting for Roblox") : T("Motion blur spento", "Motion blur off")
            return
        }
        if !permissionOK {
            permissionOK = CGPreflightScreenCaptureAccess()
            if !permissionOK { statusText = T("Serve il permesso Registrazione schermo", "Screen Recording permission needed"); return }
        }
        lastActive = Date()
        guard let pid = front?.processIdentifier, let found = robloxWindow(pid: pid) else {
            hideOverlay()
            return
        }
        let (wid, bounds) = found
        let rect = cocoaRect(bounds)
        if overlay.frame != rect { overlay.setFrame(rect, display: false) }
        let scale = NSScreen.screens.first(where: { $0.frame.intersects(rect) })?.backingScaleFactor ?? 2
        var w = bounds.width * scale, h = bounds.height * scale
        let longSide = max(w, h)
        if longSide > maxCaptureSide { w *= maxCaptureSide / longSide; h *= maxCaptureSide / longSide }
        let size = CGSize(width: (w / 2).rounded() * 2, height: (h / 2).rounded() * 2)

        if stream == nil || wid != streamWindowID {
            if !starting { startStream(windowID: wid, size: size) }
            hideOverlay()
            return
        }
        if size != streamSize { updateStreamSize(size) }
        if !starting { showOverlay() }
        statusText = T("Motion blur attivo su Roblox", "Motion blur active on Roblox")
    }

    func robloxWindow(pid: pid_t) -> (CGWindowID, CGRect)? {
        guard let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID)
                as? [[String: Any]] else { return nil }
        var best: (CGWindowID, CGRect)?
        var bestArea: CGFloat = 0
        for w in list {
            guard let owner = w[kCGWindowOwnerPID as String] as? Int, owner == Int(pid),
                  let layer = w[kCGWindowLayer as String] as? Int, layer == 0,
                  let num = w[kCGWindowNumber as String] as? Int,
                  let bd = w[kCGWindowBounds as String] as? NSDictionary,
                  let rect = CGRect(dictionaryRepresentation: bd as CFDictionary) else { continue }
            let area = rect.width * rect.height
            if rect.width >= 200 && rect.height >= 150 && area > bestArea {
                bestArea = area
                best = (CGWindowID(num), rect)
            }
        }
        return best
    }

    // CoreGraphics window bounds (top-left origin) -> Cocoa screen coordinates (bottom-left origin)
    func cocoaRect(_ r: CGRect) -> NSRect {
        let mainHeight = NSScreen.screens.first?.frame.height ?? r.maxY
        return NSRect(x: r.minX, y: mainHeight - r.maxY, width: r.width, height: r.height)
    }

    func showOverlay() {
        setShared(visible: true)
        if !overlay.isVisible { overlay.orderFrontRegardless() }
    }

    func hideOverlay() {
        setShared(visible: false)
        if overlay.isVisible { overlay.orderOut(nil) }
    }

    // MARK: capture

    func makeConfig(_ size: CGSize) -> SCStreamConfiguration {
        let c = SCStreamConfiguration()
        c.width = Int(size.width)
        c.height = Int(size.height)
        c.pixelFormat = kCVPixelFormatType_32BGRA
        c.showsCursor = false
        c.minimumFrameInterval = CMTime(value: 1, timescale: 120)
        c.queueDepth = 5
        if #available(macOS 14.0, *) { c.ignoreShadowsSingleWindow = true }
        return c
    }

    func startStream(windowID: CGWindowID, size: CGSize) {
        starting = true
        stopStream()
        SCShareableContent.getExcludingDesktopWindows(false, onScreenWindowsOnly: true) { [weak self] content, error in
            DispatchQueue.main.async {
                guard let self = self else { return }
                if let error = error {
                    log("screen content: \(error)")
                    self.permissionOK = CGPreflightScreenCaptureAccess()
                    self.starting = false
                    return
                }
                guard let win = content?.windows.first(where: { $0.windowID == windowID }) else {
                    self.starting = false
                    return
                }
                let filter = SCContentFilter(desktopIndependentWindow: win)
                let s = SCStream(filter: filter, configuration: self.makeConfig(size), delegate: self)
                do {
                    try s.addStreamOutput(self, type: .screen, sampleHandlerQueue: self.captureQueue)
                } catch {
                    log("stream output: \(error)")
                    self.starting = false
                    return
                }
                self.stream = s
                self.streamWindowID = windowID
                self.streamSize = size
                s.startCapture { err in
                    DispatchQueue.main.async {
                        self.starting = false
                        if let err = err {
                            log("start capture: \(err)")
                            if self.stream === s { self.stream = nil; self.streamWindowID = 0 }
                        } else {
                            log("capturing Roblox window \(windowID) at \(Int(size.width))x\(Int(size.height))")
                        }
                    }
                }
            }
        }
    }

    func updateStreamSize(_ size: CGSize) {
        streamSize = size
        stream?.updateConfiguration(makeConfig(size)) { err in
            if let err = err { log("resize capture: \(err)") }
        }
    }

    func stopStream() {
        hideOverlay()
        if let s = stream {
            s.stopCapture { _ in }
            log("capture stopped")
        }
        stream = nil
        streamWindowID = 0
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        log("capture ended: \(error)")
        DispatchQueue.main.async {
            if self.stream === stream {
                self.stream = nil
                self.streamWindowID = 0
                self.hideOverlay()
            }
        }
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sb: CMSampleBuffer, of type: SCStreamOutputType) {
        guard type == .screen, CMSampleBufferIsValid(sb) else { return }
        guard let atts = CMSampleBufferGetSampleAttachmentsArray(sb, createIfNecessary: false) as? [[SCStreamFrameInfo: Any]],
              let raw = atts.first?[.status] as? Int, SCFrameStatus(rawValue: raw) == .complete,
              let pb = CMSampleBufferGetImageBuffer(sb) else { return }
        lock.lock()
        let visible = sharedVisible
        let amount = sharedAmount
        lock.unlock()
        guard let r = renderer else { return }
        if !visible {
            lastVisible = false
            r.reset()
            return
        }
        if !lastVisible {
            lastVisible = true
            r.reset()
        }
        r.process(pb, layer: metalLayer, amountPct: amount)
    }
}

// MARK: - Self test (run by the GitHub build): shaders, motion estimation and drawing on a synthetic frame pair

func halfToFloat(_ h: UInt16) -> Float {
    let sign: Float = (h & 0x8000) != 0 ? -1 : 1
    let e = Int((h >> 10) & 0x1f), m = Float(h & 0x3ff)
    if e == 0 { return sign * m * pow(2, -24) }
    if e == 31 { return m == 0 ? sign * .infinity : .nan }
    return sign * (1 + m / 1024) * pow(2, Float(e - 15))
}

func selfTest() -> Int32 {
    guard MTLCreateSystemDefaultDevice() != nil else {
        print("SELFTEST: no Metal device on this machine, skipped")
        return 0
    }
    guard let r = Renderer() else {
        print("SELFTEST FAILED: shaders did not compile (see ~/Library/Logs/SecretBlox.log)")
        if let t = try? String(contentsOf: logURL, encoding: .utf8) { print(t) }
        return 1
    }
    print("SELFTEST: shaders ok on \(r.device.name)")
    let w = 640, h = 360, shift = 8
    func makeFrame(_ offset: Int, dim: Bool = false) -> CVPixelBuffer? {
        var pb: CVPixelBuffer?
        let attrs: [String: Any] = [kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
                                    kCVPixelBufferMetalCompatibilityKey as String: true]
        guard CVPixelBufferCreate(nil, w, h, kCVPixelFormatType_32BGRA, attrs as CFDictionary, &pb) == kCVReturnSuccess,
              let p = pb else { return nil }
        CVPixelBufferLockBaseAddress(p, [])
        let base = CVPixelBufferGetBaseAddress(p)!.assumingMemoryBound(to: UInt8.self)
        let stride = CVPixelBufferGetBytesPerRow(p)
        for y in 0..<h {
            for x in 0..<w {
                // noise in 4x4 cells moving right by `offset`; the bottom 40 rows are a still "HUD"
                let sx = y >= h - 40 ? x : x - offset
                var v = UInt32(truncatingIfNeeded: ((sx >> 2) &* 73856093) ^ ((y >> 2) &* 19349663))
                v = (v ^ (v >> 13)) &* 1274126177
                let c = dim ? UInt8(truncatingIfNeeded: (v >> 24) * 7 / 10) : UInt8(truncatingIfNeeded: v >> 24)
                let o = y * stride + x * 4
                base[o] = c; base[o + 1] = c; base[o + 2] = c; base[o + 3] = 255
            }
        }
        CVPixelBufferUnlockBaseAddress(p, [])
        return p
    }
    let layer = CAMetalLayer()
    layer.pixelFormat = .bgra8Unorm
    layer.framebufferOnly = false
    guard let a = makeFrame(0), let b = makeFrame(shift), let c = makeFrame(2 * shift) else {
        print("SELFTEST FAILED: could not make test frames"); return 1
    }
    r.process(a, layer: layer, amountPct: 100)
    r.process(b, layer: layer, amountPct: 100)
    r.process(c, layer: layer, amountPct: 100)
    guard let mv = r.mvA, let cb = r.queue.makeCommandBuffer(), let bl = cb.makeBlitCommandEncoder() else { return 1 }
    let bpr = mv.width * 8
    guard let buf = r.device.makeBuffer(length: bpr * mv.height, options: .storageModeShared) else { return 1 }
    bl.copy(from: mv, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
            sourceSize: MTLSize(width: mv.width, height: mv.height, depth: 1),
            to: buf, destinationOffset: 0, destinationBytesPerRow: bpr, destinationBytesPerImage: bpr * mv.height)
    bl.endEncoding()
    cb.commit()
    cb.waitUntilCompleted()
    let px = buf.contents().assumingMemoryBound(to: UInt16.self)
    let expected = Float(shift) / 4
    var good = 0, total = 0, still = 0, stillTotal = 0
    let hudRow = (h - 40) / 4 / 8 + 1
    for y in 1..<(mv.height - 1) {
        for x in 1..<(mv.width - 1) {
            let i = (y * mv.width + x) * 4
            let vx = halfToFloat(px[i]), vy = halfToFloat(px[i + 1])
            if y >= hudRow {
                stillTotal += 1
                if abs(vx) < 0.5 && abs(vy) < 0.5 { still += 1 }
            } else {
                total += 1
                if abs(vx - expected) < 0.5 && abs(vy) < 0.5 { good += 1 }
            }
        }
    }
    let movingOK = Double(good) / Double(max(total, 1))
    print("SELFTEST: moving blocks with the right vector \(good)/\(total), still HUD blocks \(still)/\(stillTotal)")
    if movingOK < 0.8 { print("SELFTEST FAILED: motion vectors are wrong"); return 1 }

    // Rain: short white streaks in new places every frame, over the moving scene. They must stay sharp (nothing drawn
    // over them) while the scene around them gets blurred.
    func rainDrops(_ frame: Int) -> [(Int, Int)] {
        (0..<90).map { k in
            let a = k * 7919 + frame * 104729, b = k * 6271 + frame * 92821
            return (a % (w - 40) + 20, b % (h - 140) + 40)
        }
    }
    func makeRainFrame(_ offset: Int, _ frame: Int) -> CVPixelBuffer? {
        guard let p = makeFrame(offset, dim: true) else { return nil }   // a scene darker than the rain, like real rain
        CVPixelBufferLockBaseAddress(p, [])
        let base = CVPixelBufferGetBaseAddress(p)!.assumingMemoryBound(to: UInt8.self)
        let stride = CVPixelBufferGetBytesPerRow(p)
        for (x, y0) in rainDrops(frame) {
            for y in y0..<(y0 + 18) { let o = y * stride + x * 4; base[o] = 255; base[o + 1] = 255; base[o + 2] = 255 }
        }
        CVPixelBufferUnlockBaseAddress(p, [])
        return p
    }
    let td = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: w, height: h, mipmapped: false)
    td.usage = [.renderTarget, .shaderRead]
    td.storageMode = .private
    guard let target = r.device.makeTexture(descriptor: td) else { return 1 }
    r.testTarget = target
    r.reset()
    for f in 0..<4 {
        guard let p = makeRainFrame(f * shift, f) else { return 1 }
        r.process(p, layer: layer, amountPct: 100)
    }
    let obpr = w * 4
    guard let ob = r.device.makeBuffer(length: obpr * h, options: .storageModeShared),
          let cb2 = r.queue.makeCommandBuffer(), let bl2 = cb2.makeBlitCommandEncoder() else { return 1 }
    bl2.copy(from: target, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
             sourceSize: MTLSize(width: w, height: h, depth: 1), to: ob, destinationOffset: 0,
             destinationBytesPerRow: obpr, destinationBytesPerImage: obpr * h)
    bl2.endEncoding()
    cb2.commit()
    cb2.waitUntilCompleted()
    let op = ob.contents().assumingMemoryBound(to: UInt8.self)
    var isRain = [Bool](repeating: false, count: w * h), nearRain = [Bool](repeating: false, count: w * h)
    for (x, y0) in rainDrops(3) {
        for y in y0..<(y0 + 18) {
            isRain[y * w + x] = true
            for dx in -12...12 where x + dx >= 0 && x + dx < w { nearRain[y * w + x + dx] = true }
        }
    }
    var rainA = 0.0, rainN = 0, sceneA = 0.0, sceneN = 0
    for y in 40..<(h - 80) {
        for x in 16..<(w - 16) {
            let alpha = Double(op[y * obpr + x * 4 + 3]) / 255
            if isRain[y * w + x] { rainA += alpha; rainN += 1 }
            else if !nearRain[y * w + x] { sceneA += alpha; sceneN += 1 }
        }
    }
    rainA /= Double(max(rainN, 1)); sceneA /= Double(max(sceneN, 1))
    print(String(format: "SELFTEST: rain covered %.2f (must stay near 0), moving scene blurred %.2f", rainA, sceneA))
    if rainA > 0.15 { print("SELFTEST FAILED: the rain gets smeared"); return 1 }
    if sceneA < 0.3 { print("SELFTEST FAILED: the moving scene is not blurred"); return 1 }

    // Fence: thin bars every 14 px in front of a scene of big shapes, the camera turning fast (26 px a frame, past the
    // block search range on its own): the bars must move with the camera, not jump to a look-alike one bar away.
    func makeFenceFrame(_ offset: Int) -> CVPixelBuffer? {
        var pb: CVPixelBuffer?
        let attrs: [String: Any] = [kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
                                    kCVPixelBufferMetalCompatibilityKey as String: true]
        guard CVPixelBufferCreate(nil, w, h, kCVPixelFormatType_32BGRA, attrs as CFDictionary, &pb) == kCVReturnSuccess,
              let p = pb else { return nil }
        CVPixelBufferLockBaseAddress(p, [])
        let base = CVPixelBufferGetBaseAddress(p)!.assumingMemoryBound(to: UInt8.self)
        let stride = CVPixelBufferGetBytesPerRow(p)
        for y in 0..<h {
            for x in 0..<w {
                let sx = x - offset + 4000
                var v = UInt32(truncatingIfNeeded: ((sx / 24) &* 73856093) ^ ((y / 24) &* 19349663))
                v = (v ^ (v >> 13)) &* 1274126177
                var c = UInt8(truncatingIfNeeded: 60 + (v >> 24) * 150 / 255)
                let rail = (130..<136).contains(y) || (226..<232).contains(y)
                if (120..<240).contains(y) && (sx % 14 < 4 || rail) { c = 25 }
                let o = y * stride + x * 4
                base[o] = c; base[o + 1] = c; base[o + 2] = c; base[o + 3] = 255
            }
        }
        CVPixelBufferUnlockBaseAddress(p, [])
        return p
    }
    r.reset()
    let fenceShift = 26
    for f in 0..<5 {
        guard let p = makeFenceFrame(f * fenceShift) else { return 1 }
        r.process(p, layer: layer, amountPct: 100)
    }
    guard let fmv = r.mvA, let cb3 = r.queue.makeCommandBuffer(), let bl3 = cb3.makeBlitCommandEncoder() else { return 1 }
    let fbpr = fmv.width * 8
    guard let fbuf = r.device.makeBuffer(length: fbpr * fmv.height, options: .storageModeShared) else { return 1 }
    bl3.copy(from: fmv, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
             sourceSize: MTLSize(width: fmv.width, height: fmv.height, depth: 1),
             to: fbuf, destinationOffset: 0, destinationBytesPerRow: fbpr, destinationBytesPerImage: fbpr * fmv.height)
    bl3.endEncoding()
    cb3.commit()
    cb3.waitUntilCompleted()
    let fpx = fbuf.contents().assumingMemoryBound(to: UInt16.self)
    var fGood = 0, fTotal = 0
    for y in 4...6 {   // blocks over the fence (rows 128-223)
        for x in 1..<(fmv.width - 1) {
            let i = (y * fmv.width + x) * 4
            fTotal += 1
            if abs(halfToFloat(fpx[i]) - Float(fenceShift) / 4) < 1.0 && abs(halfToFloat(fpx[i + 1])) < 1.0 { fGood += 1 }
        }
    }
    print("SELFTEST: fence blocks moving with the camera \(fGood)/\(fTotal)")
    if Double(fGood) < 0.8 * Double(fTotal) { print("SELFTEST FAILED: the fence tears (look-alike motion)"); return 1 }
    print("SELFTEST PASSED")
    return 0
}

if CommandLine.arguments.contains("--selftest") { exit(selfTest()) }

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
