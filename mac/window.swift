// SecretBlox for Mac: the settings window, the same one as on Windows and Linux.
//
//   - Play: the last games played (read from Roblox's own logs in ~/Library/Logs/Roblox), with their icons from Roblox;
//     play again, go back to the last server, or pick a public server (players, average ping, FPS). Joining opens
//     roblox://experiences/start?placeId=...&gameInstanceId=..., Roblox's own link.
//   - Motion blur (beta), general and updates.
// Names, icons and servers come from Roblox's public web API, without logging in.

import AppKit
import ServiceManagement

// MARK: - Last games (Roblox's logs)

struct RecentGame {
    var universe: Int64 = 0, rootPlace: Int64 = 0, lastPlace: Int64 = 0, lastTime: Int64 = 0
    var job = "", name = ""
    var place: Int64 { rootPlace > 0 ? rootPlace : lastPlace }
}

struct ServerInfo {
    var id = ""
    var playing = 0, maxPlayers = 0, ping = 0
    var fps = 0.0
}

let supportDir: URL = {
    let u = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("SecretBlox")
    try? FileManager.default.createDirectory(at: u.appendingPathComponent("icone"), withIntermediateDirectories: true)
    return u
}()
let recentURL = supportDir.appendingPathComponent("recent.txt")
func iconURL(_ universe: Int64) -> URL { supportDir.appendingPathComponent("icone/\(universe).png") }
let robloxLogsDir = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs/Roblox")

func leadingNumber<S: StringProtocol>(_ s: S) -> Int64 {
    Int64(String(s.prefix(while: { $0.isASCII && $0.isNumber }))) ?? 0
}

let isoFormatter: DateFormatter = {
    let f = DateFormatter()
    f.locale = Locale(identifier: "en_US_POSIX")
    f.timeZone = TimeZone(identifier: "UTC")
    f.dateFormat = "yyyy-MM-dd'T'HH:mm:ss"
    return f
}()

/// The first "YYYY-MM-DDTHH:MM:SS" in a log line (UTC), as unix seconds
func isoToUnix<S: StringProtocol>(_ line: S) -> Int64 {
    guard let r = line.range(of: "[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}", options: .regularExpression),
          let d = isoFormatter.date(from: String(line[r])) else { return 0 }
    return Int64(d.timeIntervalSince1970)
}

/// "! Joining game '<server>' place <id>", then "game_join_loadtime: placeid:<id>, ..., universeid:<id>"
func parseJoins(_ text: String, _ games: inout [RecentGame]) {
    var job = ""
    var jobPlace: Int64 = 0
    for line in text.split(separator: "\n") {
        if let r = line.range(of: "! Joining game '") {
            let rest = line[r.upperBound...]
            if let q = rest.firstIndex(of: "'") {
                job = String(rest[..<q])
                jobPlace = rest.range(of: " place ").map { leadingNumber(rest[$0.upperBound...]) } ?? 0
                if job.count > 64 || job.contains(where: { !($0.isHexDigit || $0 == "-") }) { job = "" }
            }
            continue
        }
        guard let r = line.range(of: "game_join_loadtime: placeid:") else { continue }
        let place = leadingNumber(line[r.upperBound...])
        var universe: Int64 = 0
        if let u = line.range(of: "universeid:", range: r.upperBound..<line.endIndex) {
            universe = leadingNumber(line[u.upperBound...])
        }
        let when = isoToUnix(line)
        guard place > 0, universe > 0, when > 0 else { continue }
        var i = games.firstIndex(where: { $0.universe == universe })
        if i == nil {
            games.append(RecentGame(universe: universe))
            i = games.count - 1
        }
        if when >= games[i!].lastTime {
            games[i!].lastTime = when
            games[i!].lastPlace = place
            games[i!].job = jobPlace == place ? job : ""
        }
    }
}

func loadRecent() -> ([RecentGame], Int64) {
    var games: [RecentGame] = []
    var mark: Int64 = 0
    guard let text = try? String(contentsOf: recentURL, encoding: .utf8) else { return ([], 0) }
    for line in text.split(separator: "\n") {
        if line.hasPrefix("mark=") { mark = leadingNumber(line.dropFirst(5)); continue }
        let f = line.split(separator: "\t", omittingEmptySubsequences: false).map(String.init)
        guard f.count >= 6, let u = Int64(f[0]), u > 0 else { continue }
        games.append(RecentGame(universe: u, rootPlace: Int64(f[1]) ?? 0, lastPlace: Int64(f[2]) ?? 0,
                                lastTime: Int64(f[3]) ?? 0, job: f[4], name: f[5]))
    }
    return (games, mark)
}

func saveRecent(_ games: [RecentGame], _ mark: Int64) {
    var t = "# SecretBlox: the last games played (for the launcher)\nmark=\(mark)\n"
    for g in games {
        t += "\(g.universe)\t\(g.rootPlace)\t\(g.lastPlace)\t\(g.lastTime)\t\(g.job)\t\(g.name.replacingOccurrences(of: "\t", with: " "))\n"
    }
    try? t.write(to: recentURL, atomically: true, encoding: .utf8)
}

var logRead: [String: Int] = [:]   // how far each log was read

/// New joins in Roblox's logs since the last look; true when something changed
func scanLogs(_ games: inout [RecentGame], _ mark: inout Int64) -> Bool {
    let keys: [URLResourceKey] = [.contentModificationDateKey]
    guard let files = try? FileManager.default.contentsOfDirectory(at: robloxLogsDir, includingPropertiesForKeys: keys)
    else { return false }
    var newest = mark
    var changed = false
    for f in files where f.pathExtension == "log" {
        let t = Int64(((try? f.resourceValues(forKeys: Set(keys)))?.contentModificationDate ?? .distantPast)
            .timeIntervalSince1970 * 1000)
        guard t > mark, let data = try? Data(contentsOf: f, options: .mappedIfSafe) else { continue }
        // a log that grows (Roblox is running) is read again only from a little before where the last read stopped
        let done = logRead[f.path] ?? 0
        let from = done > data.count ? 0 : max(0, done - (64 << 10))
        let part = data.subdata(in: from..<min(data.count, from + (64 << 20)))
        logRead[f.path] = from + part.count
        parseJoins(String(decoding: part, as: UTF8.self), &games)
        newest = max(newest, t)
        changed = true
    }
    games.sort { $0.lastTime > $1.lastTime }
    if games.count > 12 { games.removeLast(games.count - 12) }
    mark = newest
    return changed
}

/// Game names often carry emoji: left out, like on the other systems
func cleanName(_ s: String) -> String {
    var out = String(s.unicodeScalars.filter { u in
        !(u.value >= 0x1F000 || (0x2600...0x27BF).contains(u.value) || (0x2B00...0x2BFF).contains(u.value) ||
          u.value == 0xFE0F || u.value == 0x200D || u.value == 0x20E3)
    }.map(Character.init))
    out = out.split(separator: " ").joined(separator: " ")
    for e in ["[] ", "() ", "[ ] "] where out.hasPrefix(e) { out = String(out.dropFirst(e.count)) }
    return out.isEmpty ? "?" : out
}

func ago(_ t: Int64) -> String {
    let d = max(0, Int64(Date().timeIntervalSince1970) - t)
    if d < 90 { return T("adesso", "just now") }
    if d < 3600 { return String(format: T("%d minuti fa", "%d minutes ago"), Int(d / 60)) }
    if d < 7200 { return T("un'ora fa", "an hour ago") }
    if d < 86400 { return String(format: T("%d ore fa", "%d hours ago"), Int(d / 3600)) }
    if d < 2 * 86400 { return T("ieri", "yesterday") }
    return String(format: T("%d giorni fa", "%d days ago"), Int(d / 86400))
}

func joinRoblox(_ place: Int64, _ job: String) -> Bool {
    var s = "roblox://experiences/start?placeId=\(place)"
    if !job.isEmpty { s += "&gameInstanceId=\(job)" }
    log("launcher: join place \(place) \(job.isEmpty ? "(any server)" : job)")
    guard let url = URL(string: s) else { return false }
    return NSWorkspace.shared.open(url)
}

func getJSON(_ url: String, _ done: @escaping (Int, Any?) -> Void) {
    guard let u = URL(string: url) else { done(0, nil); return }
    var req = URLRequest(url: u, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 20)
    req.setValue("SecretBlox/\(sbBuild)", forHTTPHeaderField: "User-Agent")
    URLSession.shared.dataTask(with: req) { data, resp, _ in
        let code = (resp as? HTTPURLResponse)?.statusCode ?? 0
        let obj = data.flatMap { try? JSONSerialization.jsonObject(with: $0) }
        DispatchQueue.main.async { done(code, obj) }
    }.resume()
}

func dataArray(_ obj: Any?) -> [[String: Any]] { ((obj as? [String: Any])?["data"] as? [[String: Any]]) ?? [] }
func num(_ v: Any?) -> Int64 { (v as? NSNumber)?.int64Value ?? 0 }

// MARK: - Views

let comic = NSFont(name: "Comic Sans MS", size: 13) ?? NSFont.systemFont(ofSize: 13)
let comicBold = NSFont(name: "Comic Sans MS Bold", size: 13) ?? NSFont.boldSystemFont(ofSize: 13)

final class FlippedView: NSView {
    override var isFlipped: Bool { true }
}

/// The window's look: galaxy (a still picture behind the window, dark see-through panels, light text), classic, or
/// classic dark (the classic window in the Mac's dark appearance)
var galaxyLook: Bool { let t = Settings.d.string(forKey: "theme"); return t != "classic" && t != "dark" }
var darkLook: Bool { Settings.d.string(forKey: "theme") == "dark" }

/// The galaxy picture, filling the view (cut, never stretched)
final class GalaxyView: NSView {
    let image = Bundle.main.image(forResource: "galaxy")
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        guard let img = image, img.size.width > 0, img.size.height > 0 else {
            NSColor(calibratedRed: 0.08, green: 0.02, blue: 0.16, alpha: 1).setFill()
            bounds.fill()
            return
        }
        let sc = max(bounds.width / img.size.width, bounds.height / img.size.height)
        let w = bounds.width / sc, h = bounds.height / sc
        img.draw(in: bounds, from: NSRect(x: (img.size.width - w) / 2, y: (img.size.height - h) / 2, width: w, height: h),
                 operation: .copy, fraction: 1, respectFlipped: true, hints: nil)
    }
}

final class BannerView: NSView {
    let image = Bundle.main.image(forResource: "banner")
    var galaxy: NSImage?        // galaxy look: the window's picture, which the banner's lower half fades into
    var windowSize = NSSize.zero
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        if let img = image {
            img.draw(in: bounds, from: .zero, operation: .copy, fraction: 1, respectFlipped: true, hints: nil)
        } else {
            NSColor(calibratedRed: 0.12, green: 0.03, blue: 0.24, alpha: 1).setFill()
            bounds.fill()
        }
        if let g = galaxy, g.size.width > 0, windowSize.width > 0 {
            // the same part of the galaxy as behind the window (see GalaxyView), drawn over the banner in thin strips
            // that get more opaque towards the bottom
            let sc = max(windowSize.width / g.size.width, windowSize.height / g.size.height)
            let ox = (g.size.width - windowSize.width / sc) / 2, oy = (g.size.height - windowSize.height / sc) / 2
            let start = bounds.height * 0.55, strip: CGFloat = 2
            var y = start
            while y < bounds.height {
                let hgt = min(strip, bounds.height - y)
                let a = (y + hgt / 2 - start) / (bounds.height - start)
                let src = NSRect(x: ox, y: g.size.height - (oy + (y + hgt) / sc), width: bounds.width / sc, height: hgt / sc)
                g.draw(in: NSRect(x: 0, y: y, width: bounds.width, height: hgt), from: src, operation: .sourceOver,
                       fraction: a, respectFlipped: true, hints: nil)
                y += strip
            }
        }
        let size = bounds.height * 0.42
        let font = NSFont(name: "Comic Sans MS Bold", size: size) ?? NSFont.boldSystemFont(ofSize: size)
        let x = bounds.width * 132 / 1200, y = (bounds.height - font.ascender + font.descender) / 2 - 2
        let shadow: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: NSColor(calibratedRed: 0.07, green: 0, blue: 0.14, alpha: 0.8)]
        ("SecretBlox" as NSString).draw(at: NSPoint(x: x + 2, y: y + 3), withAttributes: shadow)
        let main: [NSAttributedString.Key: Any] = [
            .font: font, .foregroundColor: NSColor(calibratedRed: 0.92, green: 0.88, blue: 1, alpha: 1),
            .strokeColor: NSColor(calibratedRed: 0.5, green: 0, blue: 1, alpha: 1), .strokeWidth: -3.0,
        ]
        ("SecretBlox" as NSString).draw(at: NSPoint(x: x, y: y), withAttributes: main)
    }
}

final class TileView: NSView {
    var image: NSImage?
    var name = ""
    var selected = false { didSet { needsDisplay = true } }
    var onClick: (() -> Void)?
    var onDouble: (() -> Void)?
    override var isFlipped: Bool { true }
    override func mouseDown(with e: NSEvent) {
        if e.clickCount >= 2 { onDouble?() } else { onClick?() }
    }
    override func draw(_ dirtyRect: NSRect) {
        if selected {
            let r = NSBezierPath(roundedRect: bounds.insetBy(dx: 1, dy: 1), xRadius: 9, yRadius: 9)
            (galaxyLook || darkLook ? NSColor(calibratedRed: 0.5, green: 0, blue: 1, alpha: 0.42)
                        : NSColor(calibratedRed: 0.95, green: 0.93, blue: 1, alpha: 1)).setFill()
            r.fill()
            (galaxyLook || darkLook ? NSColor(calibratedRed: 0.7, green: 0.53, blue: 1, alpha: 1)
                        : NSColor(calibratedRed: 0.5, green: 0, blue: 1, alpha: 1)).setStroke()
            r.lineWidth = 2
            r.stroke()
        }
        let s: CGFloat = 72
        let icon = NSRect(x: (bounds.width - s) / 2, y: 6, width: s, height: s)
        NSGraphicsContext.saveGraphicsState()
        NSBezierPath(roundedRect: icon, xRadius: s * 0.18, yRadius: s * 0.18).addClip()
        if let img = image {
            img.draw(in: icon, from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: nil)
        } else {
            NSColor(calibratedRed: 0.27, green: 0.08, blue: 0.47, alpha: 1).setFill()
            icon.fill()
            let q: [NSAttributedString.Key: Any] = [.font: NSFont(name: "Comic Sans MS Bold", size: 34) ?? comicBold,
                                                    .foregroundColor: NSColor(calibratedRed: 0.9, green: 0.82, blue: 1, alpha: 1)]
            let qs = ("?" as NSString).size(withAttributes: q)
            ("?" as NSString).draw(at: NSPoint(x: icon.midX - qs.width / 2, y: icon.midY - qs.height / 2), withAttributes: q)
        }
        NSGraphicsContext.restoreGraphicsState()
        let p = NSMutableParagraphStyle()
        p.alignment = .center
        p.lineBreakMode = .byWordWrapping
        let attrs: [NSAttributedString.Key: Any] = [.font: selected ? comicBold : comic, .foregroundColor: NSColor.labelColor,
                                                    .paragraphStyle: p]
        let text = NSRect(x: 3, y: 6 + s + 4, width: bounds.width - 6, height: bounds.height - s - 12)
        (name as NSString).draw(with: text, options: [.usesLineFragmentOrigin, .truncatesLastVisibleLine], attributes: attrs)
    }
}

// MARK: - The window

final class SettingsWindow: NSObject, NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate {
    unowned let app: AppDelegate
    let window: NSWindow
    let root = FlippedView()
    var recent: [RecentGame] = []
    var mark: Int64 = 0
    var servers: [ServerInfo] = []
    var sel = 0
    var srvSerial = 0
    var tiles: [TileView] = []
    var noGames: NSTextField!
    var lastPlayed: NSTextField!
    var srvLabel: NSTextField!
    var sortPopup: NSPopUpButton!
    var table: NSTableView!
    var playBtn: NSButton!, rejoinBtn: NSButton!, joinBtn: NSButton!, refreshBtn: NSButton!
    var blurCheck: NSButton!, loginCheck: NSButton!, updCheck: NSButton!
    var slider: NSSlider!
    var amountLabel: NSTextField!
    var status: NSTextField!
    var versionLabel: NSTextField!
    var updateBtn: NSButton!
    var langPopup: NSPopUpButton!
    var lookPopup: NSPopUpButton!
    var timer: Timer?
    var lastScan = Date.distantPast

    static let W: CGFloat = 960, H: CGFloat = 600

    init(app: AppDelegate) {
        self.app = app
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: SettingsWindow.W, height: SettingsWindow.H),
                          styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
        super.init()
        window.title = "SecretBlox (alpha)"
        window.isReleasedWhenClosed = false
        window.delegate = self
        if galaxyLook || darkLook { window.appearance = NSAppearance(named: .darkAqua) }   // light text
        root.frame = NSRect(x: 0, y: 0, width: SettingsWindow.W, height: SettingsWindow.H)
        root.wantsLayer = true
        window.contentView = root
        build()
        (recent, mark) = loadRecent()
        _ = scanLogs(&recent, &mark)
        saveRecent(recent, mark)
        refreshLauncher()
        fetchMeta()
        requestServers()
        refreshStatus()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.everySecond() }
        window.center()
    }

    func show() {
        NSApp.activate(ignoringOtherApps: true)
        window.makeKeyAndOrderFront(nil)
        app.checkUpdateSoon()
    }

    func windowWillClose(_ notification: Notification) { timer?.invalidate() }

    // MARK: building

    func label(_ s: String, _ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat = 18, bold: Bool = false,
               wrap: Bool = false) -> NSTextField {
        let l = wrap ? NSTextField(wrappingLabelWithString: s) : NSTextField(labelWithString: s)
        l.font = bold ? comicBold : comic
        l.frame = NSRect(x: x, y: y, width: w, height: h)
        if !wrap { l.lineBreakMode = .byTruncatingTail }
        root.addSubview(l)
        return l
    }

    func button(_ s: String, _ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ action: Selector, bold: Bool = false) -> NSButton {
        let b = NSButton(title: s, target: self, action: action)
        b.font = bold ? comicBold : comic
        b.bezelStyle = .rounded
        b.frame = NSRect(x: x, y: y, width: w, height: 30)
        root.addSubview(b)
        return b
    }

    func check(_ s: String, _ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ on: Bool, _ action: Selector) -> NSButton {
        let b = NSButton(checkboxWithTitle: s, target: self, action: action)
        b.font = comic
        b.state = on ? .on : .off
        b.frame = NSRect(x: x, y: y, width: w, height: 20)
        root.addSubview(b)
        return b
    }

    func group(_ title: String, _ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) {
        if galaxyLook {   // a dark see-through panel with a thin lavender edge, its title inside
            let b = NSBox(frame: NSRect(x: x, y: y - 4, width: w, height: h + 4))
            b.boxType = .custom
            b.titlePosition = .noTitle
            b.fillColor = NSColor(calibratedRed: 0.055, green: 0.02, blue: 0.13, alpha: 0.78)
            b.borderColor = NSColor(calibratedRed: 0.73, green: 0.55, blue: 1, alpha: 0.5)
            b.borderWidth = 1
            b.cornerRadius = 12
            root.addSubview(b)
            let t = label(title, x + 14, y + 2, w - 28, 20, bold: true)
            t.textColor = .white
            return
        }
        let b = NSBox(frame: NSRect(x: x, y: y, width: w, height: h))
        b.title = title
        b.titleFont = comicBold
        b.titlePosition = .atTop
        root.addSubview(b)
    }

    func build() {
        let W = SettingsWindow.W, H = SettingsWindow.H
        if galaxyLook { root.addSubview(GalaxyView(frame: NSRect(x: 0, y: 0, width: W, height: H))) }
        let banner = BannerView(frame: NSRect(x: 0, y: 0, width: W, height: W / 10))
        root.addSubview(banner)
        if galaxyLook {   // the banner's lower half fades into the galaxy
            banner.galaxy = Bundle.main.image(forResource: "galaxy")
            banner.windowSize = NSSize(width: W, height: H)
        }
        var y = W / 10 + 8

        // ---- Play
        group(T("Gioca  (gli ultimi giochi a cui hai giocato)", "Play  (the last games you played)"), 12, y, W - 24, 200)
        for i in 0..<6 {
            let t = TileView(frame: NSRect(x: 26 + CGFloat(i) * 98, y: y + 26, width: 92, height: 124))
            t.onClick = { [weak self] in self?.select(i) }
            t.onDouble = { [weak self] in self?.play(i, lastServer: false) }
            root.addSubview(t)
            tiles.append(t)
        }
        noGames = label(T("Qui compariranno gli ultimi giochi a cui hai giocato su Roblox (anche con Froststrap e Bloxstrap). Entra in un gioco e poi torna qui: potrai rientrarci con un clic e scegliere il server.",
                          "The last games you played on Roblox will show up here (also with Froststrap and Bloxstrap). Join a game, then come back: you can play it again with one click and pick the server."),
                        28, y + 46, 560, 70, wrap: true)
        playBtn = button(T("Gioca", "Play"), 24, y + 158, 110, #selector(playClicked), bold: true)
        rejoinBtn = button(T("Ultimo server", "Last server"), 138, y + 158, 150, #selector(rejoinClicked))
        lastPlayed = label("", 296, y + 164, 300)
        let sx: CGFloat = 620, sw = W - 28 - sx
        srvLabel = label(T("Server", "Servers"), sx, y + 28, sw - 160, 18, bold: true)
        sortPopup = NSPopUpButton(frame: NSRect(x: sx + sw - 154, y: y + 22, width: 154, height: 26), pullsDown: false)
        sortPopup.font = comic
        sortPopup.addItems(withTitles: [T("Ping più basso", "Lowest ping"), T("Più giocatori", "Most players"),
                                        T("Meno giocatori", "Fewest players")])
        sortPopup.selectItem(at: min(max(Settings.d.integer(forKey: "serverSort"), 0), 2))
        sortPopup.target = self
        sortPopup.action = #selector(sortChanged)
        root.addSubview(sortPopup)
        table = NSTableView()
        for (i, (title, w)) in [(T("Giocatori", "Players"), 100.0), (T("Ping medio", "Average ping"), 110.0), ("FPS", 70.0)].enumerated() {
            let c = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("c\(i)"))
            c.title = title
            c.width = CGFloat(w)
            c.headerCell.font = comic
            table.addTableColumn(c)
        }
        table.dataSource = self
        table.delegate = self
        table.rowHeight = 20
        table.target = self
        table.doubleAction = #selector(joinClicked)
        let scroll = NSScrollView(frame: NSRect(x: sx, y: y + 54, width: sw, height: 98))
        scroll.documentView = table
        scroll.hasVerticalScroller = true
        scroll.borderType = .bezelBorder
        root.addSubview(scroll)
        joinBtn = button(T("Entra nel server", "Join server"), sx - 4, y + 158, 170, #selector(joinClicked), bold: true)
        refreshBtn = button(T("Aggiorna lista", "Refresh list"), sx + sw - 136, y + 158, 140, #selector(refreshClicked))
        y += 212

        // ---- Motion blur (beta)
        let lw: CGFloat = 460
        group("Motion blur  (beta)", 12, y, lw, 214)
        blurCheck = check(T("Motion blur su Roblox (beta)", "Motion blur in Roblox (beta)"), 28, y + 28, lw - 32,
                          Settings.enabled, #selector(blurToggled))
        let warn = label(T("Beta: con pochi FPS può dare problemi visivi. Consigliati almeno 120 FPS.",
                           "Beta: with low FPS it can glitch the picture. At least 120 FPS recommended."),
                         28, y + 54, lw - 32, 36, wrap: true)
        warn.textColor = galaxyLook || darkLook ? NSColor(calibratedRed: 1, green: 0.7, blue: 0.42, alpha: 1)
                                    : NSColor(calibratedRed: 0.69, green: 0.28, blue: 0, alpha: 1)
        _ = label(T("Lunghezza scia", "Trail length"), 28, y + 100, 110)
        slider = NSSlider(value: Double(Settings.amount), minValue: 25, maxValue: 300, target: self, action: #selector(amountChanged))
        slider.numberOfTickMarks = 12
        slider.allowsTickMarkValuesOnly = true
        slider.frame = NSRect(x: 140, y: y + 96, width: 240, height: 26)
        root.addSubview(slider)
        amountLabel = label("\(Settings.amount)%", 388, y + 100, 60, bold: true)
        status = label("", 28, y + 130, lw - 32, 54, wrap: true)
        _ = button(T("Apri il diario", "Open the log"), lw - 136, y + 178, 140, #selector(openLogClicked))

        // ---- General and updates (right)
        let rx: CGFloat = 12 + lw + 12, rw = W - 12 - rx
        group(T("Generale", "General"), rx, y, rw, 96)
        loginCheck = check(T("Avvia all'accesso", "Open at login"), rx + 16, y + 28, 200,
                           SMAppServiceIsOn(), #selector(loginToggled))
        _ = label(T("Aspetto", "Look"), rx + 224, y + 28, 70)
        lookPopup = NSPopUpButton(frame: NSRect(x: rx + 296, y: y + 22, width: rw - 312, height: 26), pullsDown: false)
        lookPopup.font = comic
        lookPopup.addItems(withTitles: [T("Galassia", "Galaxy"), T("Classico", "Classic"), T("Classico (scuro)", "Classic (dark)")])
        lookPopup.selectItem(at: galaxyLook ? 0 : darkLook ? 2 : 1)
        lookPopup.target = self
        lookPopup.action = #selector(lookChanged)
        root.addSubview(lookPopup)
        _ = label(T("Lingua", "Language"), rx + 16, y + 62, 70)
        langPopup = NSPopUpButton(frame: NSRect(x: rx + 90, y: y + 56, width: 220, height: 26), pullsDown: false)
        langPopup.font = comic
        langPopup.addItems(withTitles: [T("Come il Mac", "Like the Mac")] + langNames)
        langPopup.selectItem(at: (langCodes.firstIndex(of: Settings.language).map { $0 + 1 }) ?? 0)
        langPopup.target = self
        langPopup.action = #selector(languageChanged)
        root.addSubview(langPopup)

        group(T("Aggiornamenti", "Updates"), rx, y + 106, rw, 108)
        updCheck = check(T("Avvisami quando esce una nuova versione", "Tell me when a new version comes out"), rx + 16,
                         y + 134, rw - 32, Settings.d.object(forKey: "updateCheck") as? Bool ?? true, #selector(updToggled))
        versionLabel = label("", rx + 16, y + 160, rw - 32, 48, wrap: true)
        updateBtn = button(T("Aggiorna", "Update"), 12, H - 44, 150, #selector(updateClicked), bold: true)
        _ = button(T("Novità", "What's new"), 170, H - 44, 130, #selector(changesClicked))
        _ = button(T("Chiudi", "Close"), W - 128, H - 44, 116, #selector(closeClicked))
        let note = label(T("Su Mac per ora SecretBlox non cambia le impostazioni di Roblox (niente FastFlag).",
                           "On the Mac SecretBlox does not change Roblox's settings for now (no FastFlags)."),
                         312, H - 45, W - 312 - 140, 34, wrap: true)
        note.font = NSFont(name: "Comic Sans MS", size: 11.5) ?? NSFont.systemFont(ofSize: 11.5)
        updateVersionLine()
    }

    // MARK: status and updates

    func everySecond() {
        refreshStatus()
        if Date().timeIntervalSince(lastScan) > 5 {   // a game was joined while the window is open
            lastScan = Date()
            let before = recent.first?.lastTime ?? 0, count = recent.count
            if scanLogs(&recent, &mark) {
                saveRecent(recent, mark)
                refreshLauncher()
                if recent.count != count || (recent.first?.lastTime ?? 0) != before { fetchMeta() }
            }
        }
    }

    func refreshStatus() { status.stringValue = app.statusLine() }

    func updateVersionLine() {
        if let v = app.updVersion {
            var t = String(format: T("Nuova versione: SecretBlox %@!", "New version: SecretBlox %@!"), v)
            if !app.updNotes.isEmpty { t += "\n" + app.updNotes }
            versionLabel.stringValue = t
            updateBtn.isHidden = false
        } else {
            versionLabel.stringValue = String(format: T("SecretBlox %@  ·  resta attivo nella barra dei menu",
                                                        "SecretBlox %@  ·  stays active in the menu bar"), sbVersion)
            updateBtn.isHidden = true
        }
    }

    // MARK: launcher

    func refreshLauncher() {
        let n = min(recent.count, 6)
        if sel >= n { sel = 0 }
        for (i, t) in tiles.enumerated() {
            t.isHidden = i >= n
            guard i < n else { continue }
            let g = recent[i]
            t.name = g.name.isEmpty ? String(format: T("Gioco %lld", "Game %lld"), g.place) : g.name
            t.image = NSImage(contentsOf: iconURL(g.universe))
            t.toolTip = t.name
            t.selected = i == sel
            t.needsDisplay = true
        }
        noGames.isHidden = n > 0
        playBtn.isEnabled = n > 0
        rejoinBtn.isEnabled = n > 0 && !recent[sel].job.isEmpty
        joinBtn.isEnabled = n > 0
        refreshBtn.isEnabled = n > 0
        lastPlayed.stringValue = n > 0 ? T("Ultima partita: ", "Last played: ") + ago(recent[sel].lastTime) : ""
    }

    func select(_ i: Int) {
        guard i < recent.count else { return }
        let changed = i != sel
        sel = i
        refreshLauncher()
        if changed { requestServers() }
    }

    func play(_ i: Int, lastServer: Bool) {
        guard i < recent.count else { return }
        let g = recent[i]
        let ok = lastServer && !g.job.isEmpty ? joinRoblox(g.lastPlace, g.job) : joinRoblox(g.place, "")
        lastPlayed.stringValue = ok ? T("Apro Roblox...", "Opening Roblox...")
                                    : T("Non trovo Roblox (manca roblox://).", "Roblox not found (no roblox:// link).")
    }

    @objc func playClicked() { play(sel, lastServer: false) }
    @objc func rejoinClicked() { play(sel, lastServer: true) }
    @objc func refreshClicked() { requestServers() }
    @objc func sortChanged() {
        Settings.d.set(sortPopup.indexOfSelectedItem, forKey: "serverSort")
        requestServers()
    }

    @objc func joinClicked() {
        guard !recent.isEmpty else { return }
        let r = table.selectedRow
        guard r >= 0, r < servers.count else {
            lastPlayed.stringValue = T("Scegli prima un server nella lista.", "Pick a server in the list first.")
            return
        }
        let ok = joinRoblox(recent[sel].place, servers[r].id)
        lastPlayed.stringValue = ok ? T("Apro Roblox...", "Opening Roblox...")
                                    : T("Non trovo Roblox (manca roblox://).", "Roblox not found (no roblox:// link).")
    }

    func fetchMeta() {
        guard !recent.isEmpty else { return }
        let ids = recent.map { String($0.universe) }.joined(separator: ",")
        getJSON("https://games.roblox.com/v1/games?universeIds=\(ids)") { [weak self] _, obj in
            guard let self = self else { return }
            for d in dataArray(obj) {
                let id = num(d["id"])
                guard let i = self.recent.firstIndex(where: { $0.universe == id }) else { continue }
                if num(d["rootPlaceId"]) > 0 { self.recent[i].rootPlace = num(d["rootPlaceId"]) }
                if let n = d["name"] as? String, !n.isEmpty { self.recent[i].name = cleanName(n) }
            }
            saveRecent(self.recent, self.mark)
            self.refreshLauncher()
        }
        let need = recent.filter { g in
            let m = (try? iconURL(g.universe).resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate
            return m == nil || Date().timeIntervalSince(m!) > 3 * 86400
        }.map { String($0.universe) }
        guard !need.isEmpty else { return }
        getJSON("https://thumbnails.roblox.com/v1/games/icons?universeIds=\(need.joined(separator: ","))&returnPolicy=PlaceHolder&size=150x150&format=Png&isCircular=false") { [weak self] _, obj in
            for d in dataArray(obj) {
                let id = num(d["targetId"])
                guard id > 0, (d["state"] as? String) == "Completed", let s = d["imageUrl"] as? String,
                      s.hasPrefix("https://"), let url = URL(string: s) else { continue }
                URLSession.shared.dataTask(with: url) { data, _, _ in
                    guard let data = data, data.count > 8, data[1] == 0x50 else { return }   // "PNG"
                    try? data.write(to: iconURL(id), options: .atomic)
                    DispatchQueue.main.async { self?.refreshLauncher() }
                }.resume()
            }
        }
    }

    func requestServers() {
        servers = []
        table.reloadData()
        srvSerial += 1
        let serial = srvSerial
        guard sel < recent.count else {
            srvLabel.stringValue = T("Server", "Servers")
            return
        }
        srvLabel.stringValue = T("Cerco i server...", "Looking for servers...")
        let sort = sortPopup.indexOfSelectedItem
        getJSON("https://games.roblox.com/v1/games/\(recent[sel].place)/servers/Public?sortOrder=\(sort == 2 ? "Asc" : "Desc")&excludeFullGames=true&limit=100") { [weak self] code, obj in
            guard let self = self, serial == self.srvSerial else { return }
            var list: [ServerInfo] = []
            for d in dataArray(obj) {
                guard let id = d["id"] as? String, id.count <= 64,
                      !id.contains(where: { !($0.isHexDigit || $0 == "-") }) else { continue }
                list.append(ServerInfo(id: id, playing: Int(num(d["playing"])), maxPlayers: Int(num(d["maxPlayers"])),
                                       ping: Int(num(d["ping"])), fps: (d["fps"] as? NSNumber)?.doubleValue ?? 0))
            }
            switch sort {
            case 0: list.sort { ($0.ping > 0 ? $0.ping : 99999) < ($1.ping > 0 ? $1.ping : 99999) }
            case 1: list.sort { $0.playing > $1.playing }
            default: list.sort { $0.playing < $1.playing }
            }
            self.servers = list
            self.table.reloadData()
            if !list.isEmpty { self.table.selectRowIndexes(IndexSet(integer: 0), byExtendingSelection: false) }
            if code == 200 && !list.isEmpty {
                self.srvLabel.stringValue = String(format: T("%d server con posti liberi", "%d servers with free places"), list.count)
            } else {
                self.srvLabel.stringValue = code == 200 ? T("Nessun server libero ora", "No free server right now")
                                                        : T("Server non disponibili", "Servers not available")
            }
            if code == 429 {
                self.lastPlayed.stringValue = T("Roblox chiede di aspettare: riprova tra poco.", "Roblox asks to wait: try again soon.")
            } else if code != 200 {
                self.lastPlayed.stringValue = T("Roblox non risponde (internet?).", "Roblox does not answer (internet?).")
            }
        }
    }

    func numberOfRows(in tableView: NSTableView) -> Int { servers.count }

    func tableView(_ tableView: NSTableView, viewFor tableColumn: NSTableColumn?, row: Int) -> NSView? {
        let s = servers[row]
        let col = tableColumn?.identifier.rawValue ?? "c0"
        let text = col == "c0" ? "\(s.playing) / \(s.maxPlayers)" : col == "c1" ? (s.ping > 0 ? "\(s.ping) ms" : "-")
                                                                               : String(format: "%.0f", s.fps)
        let l = NSTextField(labelWithString: text)
        l.font = comic
        return l
    }

    // MARK: settings

    @objc func blurToggled() {
        Settings.enabled = blurCheck.state == .on
        log("motion blur \(Settings.enabled ? "on" : "off")")
        app.tick()
        app.buildMenu()
        refreshStatus()
    }

    @objc func amountChanged() {
        Settings.amount = Int(slider.doubleValue)
        amountLabel.stringValue = "\(Settings.amount)%"
        app.setShared(visible: app.overlay.isVisible)
    }

    @objc func loginToggled() { app.setLogin(loginCheck.state == .on) }

    @objc func languageChanged() {
        let i = langPopup.indexOfSelectedItem
        Settings.language = i <= 0 ? "auto" : langCodes[i - 1]
        app.languageChanged()
    }

    @objc func lookChanged() {
        let i = lookPopup.indexOfSelectedItem
        if i == (galaxyLook ? 0 : darkLook ? 2 : 1) { return }
        Settings.d.set(i == 0 ? "galaxy" : i == 2 ? "dark" : "classic", forKey: "theme")
        app.languageChanged()   // the window is built again, in the same place
    }

    @objc func updToggled() {
        Settings.d.set(updCheck.state == .on, forKey: "updateCheck")
        if updCheck.state == .on { app.checkUpdate() }
    }

    @objc func updateClicked() { app.downloadUpdate() }
    @objc func openLogClicked() { app.openLog() }
    @objc func changesClicked() { app.openChanges() }
    @objc func closeClicked() { window.close() }
}

func SMAppServiceIsOn() -> Bool { SMAppService.mainApp.status == .enabled }

// MARK: - The update log ("What's new")

/// Every version, newest first, in the language in use (changelog.swift, written by i18n/make.py from
/// i18n/changelog.txt). Opens from the window and the menu, and by itself once after an update.
final class ChangesWindow: NSObject, NSWindowDelegate {
    let window: NSWindow
    static let W: CGFloat = 700, H: CGFloat = 640

    override init() {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: ChangesWindow.W, height: ChangesWindow.H),
                          styleMask: [.titled, .closable, .miniaturizable], backing: .buffered, defer: false)
        super.init()
        window.title = "SecretBlox: " + T("cronologia degli aggiornamenti", "update log")
        window.isReleasedWhenClosed = false
        window.delegate = self
        let W = ChangesWindow.W, H = ChangesWindow.H
        let root = FlippedView(frame: NSRect(x: 0, y: 0, width: W, height: H))
        window.contentView = root

        let head = NSTextField(wrappingLabelWithString: String(format: T("Tutte le versioni, dalla più nuova. Tu hai la %@.",
                                                                         "Every version, newest first. You have %@."), sbVersion))
        head.font = comicBold
        head.frame = NSRect(x: 16, y: 14, width: W - 32, height: 20)
        root.addSubview(head)

        let scroll = NSScrollView(frame: NSRect(x: 16, y: 44, width: W - 32, height: H - 44 - 58))
        scroll.hasVerticalScroller = true
        scroll.borderType = .noBorder
        scroll.drawsBackground = false
        let text = NSTextView(frame: NSRect(x: 0, y: 0, width: scroll.contentSize.width, height: scroll.contentSize.height))
        text.isEditable = false
        text.isSelectable = true
        text.drawsBackground = false
        text.textContainerInset = NSSize(width: 0, height: 4)
        text.autoresizingMask = [.width]
        text.isVerticallyResizable = true
        text.isHorizontallyResizable = false
        text.minSize = NSSize(width: 0, height: scroll.contentSize.height)
        text.maxSize = NSSize(width: CGFloat.greatestFiniteMagnitude, height: CGFloat.greatestFiniteMagnitude)
        text.textContainer?.widthTracksTextView = true
        text.textStorage?.setAttributedString(ChangesWindow.attributed())
        scroll.documentView = text
        root.addSubview(scroll)

        let close = NSButton(title: T("Chiudi", "Close"), target: self, action: #selector(closeClicked))
        close.font = comic
        close.bezelStyle = .rounded
        close.keyEquivalent = "\r"
        close.frame = NSRect(x: W - 128, y: H - 44, width: 116, height: 30)
        root.addSubview(close)
        window.center()
    }

    static func attributed() -> NSAttributedString {
        let langs = ["it", "en", "ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"]
        let all = changelogText[langs.firstIndex(of: currentLang) ?? 1]
        let out = NSMutableAttributedString()
        let headFont = NSFont(name: "Comic Sans MS Bold", size: 15) ?? NSFont.boldSystemFont(ofSize: 15)
        let purple = NSColor(calibratedRed: 0.41, green: 0, blue: 0.84, alpha: 1)
        var first = true
        for raw in all.split(separator: "\n", omittingEmptySubsequences: true) {
            let line = String(raw)
            let p = NSMutableParagraphStyle()
            if line.hasPrefix("\u{2022} ") {
                p.firstLineHeadIndent = 4
                p.headIndent = 20
                p.tabStops = [NSTextTab(textAlignment: .left, location: 20)]
                p.paragraphSpacing = 5
                out.append(NSAttributedString(string: "\u{2022}\t" + String(line.dropFirst(2)) + "\n",
                                              attributes: [.font: comic, .foregroundColor: NSColor.labelColor,
                                                           .paragraphStyle: p]))
            } else {
                p.paragraphSpacingBefore = first ? 0 : 14
                p.paragraphSpacing = 5
                out.append(NSAttributedString(string: line + "\n",
                                              attributes: [.font: headFont, .foregroundColor: purple, .paragraphStyle: p]))
                first = false
            }
        }
        return out
    }

    func show() {
        Settings.d.set(sbBuild, forKey: "changesSeen")
        NSApp.activate(ignoringOtherApps: true)
        window.makeKeyAndOrderFront(nil)
    }

    @objc func closeClicked() { window.close() }
}
