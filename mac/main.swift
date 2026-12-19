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
        get { d.object(forKey: "enabled") as? Bool ?? true }
        set { d.set(newValue, forKey: "enabled") }
    }
    static var amount: Int {
        get { let v = d.integer(forKey: "amount"); return v == 0 ? 100 : v }
        set { d.set(newValue, forKey: "amount") }
    }
    /// "auto" (like macOS), "it" or "en"
    static var language: String {
        get { d.string(forKey: "language") ?? "auto" }
        set { d.set(newValue, forKey: "language") }
    }
}

/// Italian or English text, by the language setting (auto: the Mac's preferred language)
func T(_ it: String, _ en: String) -> String {
    switch Settings.language {
    case "it": return it
    case "en": return en
    default: return (Locale.preferredLanguages.first ?? "en").hasPrefix("it") ? it : en
    }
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

// Block matching: for each 8x8 block of the quarter-size luma, find where it was in the previous frame.
// Output: content motion in quarter-size pixels per frame (xy) and validity (z).
kernel void motion(texture2d<float, access::read> cur [[texture(0)]],
                   texture2d<float, access::read> prev [[texture(1)]],
                   texture2d<float, access::write> mv [[texture(2)]],
                   texture2d<float, access::read> hist [[texture(3)]],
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
    if (contrast < 0.01) { mv.write(float4(0, 0, 0, 0), gid); return; }

    // the previous vector of this block is a favoured candidate (steadier field)
    float2 h = -hist.read(gid).xy;
    int2 hc = int2(round(h));
    float sads[SW * SW];
    float best = 1e9;
    int2 bd = int2(0);
    for (int dy = -SR; dy <= SR; dy++)
        for (int dx = -SR; dx <= SR; dx++) {
            float sad = 0;
            for (int y = 0; y < BS; y++)
                for (int x = 0; x < BS; x++) {
                    int2 p = clamp(base + int2(x + dx, y + dy), int2(0), int2(W - 1, H - 1));
                    sad += abs(blk[y * BS + x] - prev.read(uint2(p)).r);
                }
            sad /= float(BS * BS);
            sad += 0.0015 * float(abs(dx) + abs(dy));
            if (dx == hc.x && dy == hc.y) sad -= 0.002;
            sads[(dy + SR) * SW + (dx + SR)] = sad;
            if (sad < best) { best = sad; bd = int2(dx, dy); }
        }
    float2 sub = float2(0);
    if (abs(bd.x) < SR) {
        float l = sads[(bd.y + SR) * SW + (bd.x - 1 + SR)], r = sads[(bd.y + SR) * SW + (bd.x + 1 + SR)];
        float den = l - 2.0 * best + r;
        if (den > 1e-6) sub.x = clamp(0.5 * (l - r) / den, -0.5, 0.5);
    }
    if (abs(bd.y) < SR) {
        float u = sads[(bd.y - 1 + SR) * SW + (bd.x + SR)], d = sads[(bd.y + 1 + SR) * SW + (bd.x + SR)];
        float den = u - 2.0 * best + d;
        if (den > 1e-6) sub.y = clamp(0.5 * (u - d) / den, -0.5, 0.5);
    }
    // cur(p) ~ prev(p + d): the content moved by -d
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
    float2 m = float2(0);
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

struct Uniforms { float amount; float maxLen; float2 size; };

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
    float a = smoothstep(0.015, 0.06, mask) * smoothstep(0.75, 2.5, len);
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
}

// MARK: - Renderer (used only on the capture queue)

final class Renderer {
    let device: MTLDevice
    let queue: MTLCommandQueue
    var cache: CVMetalTextureCache?
    let psoDown: MTLComputePipelineState
    let psoMotion: MTLComputePipelineState
    let psoSmooth: MTLComputePipelineState
    let psoDraw: MTLRenderPipelineState
    var lumaCur: MTLTexture?
    var lumaPrev: MTLTexture?
    var mvRaw: MTLTexture?
    var mvA: MTLTexture?
    var mvB: MTLTexture?
    var colorPrev: MTLTexture?
    var texW = 0
    var texH = 0
    var hasPrev = false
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
              let colorPrev = colorPrev, let cb = queue.makeCommandBuffer() else { return }
        let size = CGSize(width: w, height: h)
        if layer.device == nil { layer.device = device }
        if layer.drawableSize != size { layer.drawableSize = size }

        if let enc = cb.makeComputeCommandEncoder() {
            enc.setTexture(cur, index: 0)
            enc.setTexture(lumaCur, index: 1)
            dispatch(enc, psoDown, lumaCur.width, lumaCur.height)
            if hasPrev {
                enc.setTexture(lumaCur, index: 0)
                enc.setTexture(lumaPrev, index: 1)
                enc.setTexture(mvRaw, index: 2)
                enc.setTexture(mvA, index: 3)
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
                var u = Uniforms(amount: Float(amountPct) / 100.0, maxLen: 64.0 * max(scale, 0.5),
                                 size: SIMD2<Float>(Float(w), Float(h)))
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
        }
        self.lumaCur = lumaPrev
        self.lumaPrev = lumaCur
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
        log("SecretBlox 1.3 started (macOS \(ProcessInfo.processInfo.operatingSystemVersionString))")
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
            button.toolTip = "SecretBlox"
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
        let title = item("SecretBlox", nil, bold: true)
        title.isEnabled = false
        menu.addItem(title)
        let st = item(statusText, nil)
        st.isEnabled = false
        menu.addItem(st)
        menu.addItem(.separator())

        let on = item(T("Motion blur acceso", "Motion blur on"), #selector(toggleBlur), key: "b")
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
        for (name, code) in [(T("Come il Mac", "Like the Mac"), "auto"), ("Italiano", "it"), ("English", "en")] {
            let l = item(name, #selector(setLanguage(_:)))
            l.representedObject = code
            l.state = Settings.language == code ? .on : .off
            langSub.addItem(l)
        }
        langItem.submenu = langSub
        let login = item(T("Avvia all'accesso", "Open at login"), #selector(toggleLogin))
        login.state = SMAppService.mainApp.status == .enabled ? .on : .off
        menu.addItem(login)
        menu.addItem(langItem)
        menu.addItem(item(T("Apri il diario (log)", "Open the log"), #selector(openLog)))
        menu.addItem(.separator())
        menu.addItem(item(T("Esci da SecretBlox", "Quit SecretBlox"), #selector(quit), key: "q"))
    }

    func menuWillOpen(_ menu: NSMenu) {
        permissionOK = permissionOK || CGPreflightScreenCaptureAccess()
        buildMenu()
    }

    @objc func toggleBlur() {
        Settings.enabled.toggle()
        log("motion blur \(Settings.enabled ? "on" : "off")")
        tick()
    }

    @objc func setAmount(_ sender: NSMenuItem) {
        Settings.amount = sender.tag
        setShared(visible: overlay.isVisible)
    }

    @objc func toggleLogin() { setLogin(SMAppService.mainApp.status != .enabled) }

    @objc func setLanguage(_ sender: NSMenuItem) {
        Settings.language = (sender.representedObject as? String) ?? "auto"
        tick()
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
    print("SELFTEST PASSED")
    return 0
}

if CommandLine.arguments.contains("--selftest") { exit(selfTest()) }

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
