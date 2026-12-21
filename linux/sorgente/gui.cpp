// SecretBlox for Linux: the settings window (Qt 6), the same one as on Windows.
//
//   - Play: the last games played in Sober (read from Sober's logs), with their icons from Roblox; play again, go back to
//     the last server, or pick a public server (players, average ping, FPS). Joining opens
//     roblox://experiences/start?placeId=...&gameInstanceId=..., which Sober handles.
//   - Motion blur (beta), general, updates on the left; Roblox optimization (profile and every choice) on the right.
//
// The window changes ~/.config/secretblox/config.ini and asks the SecretBlox program (secretblox, always running) to
// apply it through its own command line. Names, icons and servers come from Roblox's public web API, without logging in.
//
// Build: c++ -std=c++17 -O2 -fPIC gui.cpp $(pkg-config --cflags --libs Qt6Widgets Qt6Network) -o secretblox-gui
// Test:  QT_QPA_PLATFORM=offscreen ./secretblox-gui --screenshot window.png [--screenshot-changes log.png]

#include <QtWidgets>
#include <QtNetwork>
#include <algorithm>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#define VERSION "1.12 alpha"
#define SB_BUILD 26

// ---------------------------------------------------------------- language (the same table as the program)
static int g_lang = 2;   // 1 it, 2 en, 3 ro, 4 es, 5 es-MX, 6 pt, 7 pt-BR, 8 fr, 9 fr-CA
static const char* const kLangCodes[10] = {"auto", "it", "en", "ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"};
static const char* const kLangNames[10] = {nullptr, "Italiano", "English", "Română", "Español (España)", "Español (México)",
                                           "Português (Portugal)", "Português (Brasil)", "Français (France)",
                                           "Français (Canada)"};
static int LangFromCode(const std::string& c) {
    std::string l = c.substr(0, 2), r = c.size() >= 5 && (c[2] == '_' || c[2] == '-') ? c.substr(3, 2) : "";
    if (l == "it") return 1;
    if (l == "en") return 2;
    if (l == "ro") return 3;
    if (l == "es") return r.empty() || r == "ES" ? 4 : 5;
    if (l == "pt") return r == "BR" ? 7 : 6;
    if (l == "fr") return r == "CA" ? 9 : 8;
    return 0;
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
    int c = g_lang - 2;
    const char* v = row[c];
    if (!v && (c == 3 || c == 5 || c == 7)) v = row[c - 1];
    return v ? v : en;
}
#define TR(it, en) Tr(it, en)
static QString Q(const char* s) { return QString::fromUtf8(s); }
static QString QT(const char* it, const char* en) { return Q(TR(it, en)); }

// ---------------------------------------------------------------- files and the program
static QString Home() { return QDir::homePath(); }
static QString CfgDir() {
    QString x = qEnvironmentVariable("XDG_CONFIG_HOME");
    return (x.isEmpty() ? Home() + "/.config" : x) + "/secretblox";
}
static QString CfgPath() { return CfgDir() + "/config.ini"; }
static QString DataDir() {
    QString x = qEnvironmentVariable("XDG_DATA_HOME");
    return (x.isEmpty() ? Home() + "/.local/share" : x) + "/secretblox";
}
static QString AutostartPath() {
    QString x = qEnvironmentVariable("XDG_CONFIG_HOME");
    return (x.isEmpty() ? Home() + "/.config" : x) + "/autostart/secretblox.desktop";
}
static QString Program() {   // the secretblox program next to this window, or the installed one
    QString here = QCoreApplication::applicationDirPath() + "/secretblox";
    if (QFileInfo(here).isExecutable()) return here;
    QString inst = Home() + "/.local/bin/secretblox";
    return QFileInfo(inst).isExecutable() ? inst : QString("secretblox");
}

// config.ini: key=value lines (comments kept)
struct Config {
    QStringList lines;
    void load() {
        QFile f(CfgPath());
        lines.clear();
        if (f.open(QIODevice::ReadOnly)) lines = QString::fromUtf8(f.readAll()).split('\n');
    }
    QString get(const QString& k, const QString& def = QString()) const {
        for (const QString& l : lines)
            if (l.startsWith(k + "=")) return l.mid(k.size() + 1).trimmed();
        return def;
    }
    int num(const QString& k, int def = 0) const {
        bool ok = false;
        int v = get(k).toInt(&ok);
        return ok ? v : def;
    }
    void set(const QString& k, const QString& v) {
        for (QString& l : lines)
            if (l.startsWith(k + "=")) { l = k + "=" + v; return; }
        if (!lines.isEmpty() && lines.last().isEmpty()) lines.insert(lines.size() - 1, k + "=" + v);
        else lines << k + "=" + v;
    }
    bool save() const {
        QDir().mkpath(CfgDir());
        QSaveFile f(CfgPath());
        if (!f.open(QIODevice::WriteOnly)) return false;
        f.write(lines.join('\n').toUtf8());
        return f.commit();
    }
};

// ---------------------------------------------------------------- recent games (Sober's logs)
struct RecentGame {
    qint64 universe = 0, rootPlace = 0, lastPlace = 0, lastTime = 0;
    QString job, name;
};
struct ServerInfo { QString id; int playing = 0, maxPlayers = 0, ping = 0; double fps = 0; };

static QString SoberLogDir() { return Home() + "/.var/app/org.vinegarhq.Sober/data/sober/sober_logs"; }
static QString RecentPath() { return DataDir() + "/recent.txt"; }
static QString IconPath(qint64 universe) { return DataDir() + "/icone/" + QString::number(universe) + ".png"; }

static qint64 IsoToUnix(const QByteArray& line) {   // the first "YYYY-MM-DDTHH:MM:SS" in the line (UTC)
    int i = line.indexOf('T');
    while (i >= 10) {
        if (line[i - 3] == '-' && line[i - 6] == '-' && line.size() > i + 8 && line[i + 3] == ':') {
            QDateTime t = QDateTime::fromString(QString::fromLatin1(line.mid(i - 10, 19)), "yyyy-MM-ddTHH:mm:ss");
            t.setTimeZone(QTimeZone::utc());
            return t.isValid() ? t.toSecsSinceEpoch() : 0;
        }
        i = line.indexOf('T', i + 1);
    }
    return 0;
}

// "! Joining game '<server>' place <id>", then "game_join_loadtime: placeid:<id>, ..., universeid:<id>". When a log has
// no load time line, the game is kept by its place (universe 0) and found with Roblox's API afterwards.
static void ParseJoins(const QByteArray& t, std::vector<RecentGame>& games) {
    QString job;
    qint64 jobPlace = 0, jobTime = 0;
    auto add = [&](qint64 universe, qint64 place, qint64 when, const QString& server) {
        RecentGame* g = nullptr;
        for (auto& x : games)
            if ((universe && x.universe == universe) || (!universe && !x.universe && x.lastPlace == place)) g = &x;
        if (!g) {
            games.push_back(RecentGame());
            g = &games.back();
            g->universe = universe;
        }
        if (when >= g->lastTime) {
            g->lastTime = when;
            g->lastPlace = place;
            g->job = server;
        }
    };
    for (const QByteArray& line : t.split('\n')) {
        int a = line.indexOf("! Joining game '");
        if (a >= 0) {
            int s = a + 16, q = line.indexOf('\'', s);
            if (q > s) {
                job = QString::fromLatin1(line.mid(s, q - s));
                int pl = line.indexOf(" place ", q);
                jobPlace = pl > 0 ? line.mid(pl + 7).split(' ').value(0).toLongLong() : 0;
                jobTime = IsoToUnix(line);
                if (job.size() > 64 || job.contains(QRegularExpression("[^0-9a-fA-F-]"))) job.clear();
                if (jobPlace > 0 && jobTime > 0) add(0, jobPlace, jobTime, job);   // replaced below when the game is known
            }
            continue;
        }
        a = line.indexOf("game_join_loadtime: placeid:");
        if (a < 0) continue;
        qint64 place = line.mid(a + 28).split(',').value(0).toLongLong();
        int u = line.indexOf("universeid:", a);
        qint64 universe = u > 0 ? line.mid(u + 11).split(',').value(0).trimmed().toLongLong() : 0;
        qint64 when = IsoToUnix(line);
        if (place <= 0 || universe <= 0 || when <= 0) continue;
        // the place-only entry of this join becomes the game's
        games.erase(std::remove_if(games.begin(), games.end(),
                                   [&](const RecentGame& g) { return !g.universe && g.lastPlace == place; }),
                    games.end());
        add(universe, place, when, jobPlace == place ? job : QString());
    }
}

static void LoadRecent(std::vector<RecentGame>& games, qint64& mark) {
    games.clear();
    mark = 0;
    QFile f(RecentPath());
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QByteArray& raw : f.readAll().split('\n')) {
        QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith("mark=")) { mark = line.mid(5).toLongLong(); continue; }
        QStringList x = QString::fromUtf8(raw).split('\t');
        if (x.size() < 6 || x[0].toLongLong() < 0 || line.startsWith('#')) continue;
        RecentGame g;
        g.universe = x[0].toLongLong();
        g.rootPlace = x[1].toLongLong();
        g.lastPlace = x[2].toLongLong();
        g.lastTime = x[3].toLongLong();
        g.job = x[4];
        g.name = x[5].trimmed();
        if (g.lastPlace > 0) games.push_back(g);
    }
}
static void SaveRecent(const std::vector<RecentGame>& games, qint64 mark) {
    QDir().mkpath(DataDir());
    QSaveFile f(RecentPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    QString t = "# SecretBlox: the last games played (for the launcher)\nmark=" + QString::number(mark) + "\n";
    for (auto& g : games)
        t += QString("%1\t%2\t%3\t%4\t%5\t%6\n").arg(g.universe).arg(g.rootPlace).arg(g.lastPlace).arg(g.lastTime)
                 .arg(g.job, QString(g.name).replace('\t', ' '));
    f.write(t.toUtf8());
    f.commit();
}

// New lines in Sober's logs since the last look.
static bool ScanLogs(std::vector<RecentGame>& games, qint64& mark) {
    qint64 newest = mark;
    bool changed = false;
    QDir d(SoberLogDir());
    for (const QFileInfo& fi : d.entryInfoList({"*.log"}, QDir::Files)) {
        qint64 t = fi.lastModified().toMSecsSinceEpoch();
        if (t <= mark) continue;
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        // a log that grows (Sober is running) is read again only from a little before where the last read stopped
        static QHash<QString, qint64> done;
        qint64& d = done[fi.filePath()];
        qint64 from = d > f.size() ? 0 : std::max<qint64>(0, d - (64 << 10));
        f.seek(from);
        QByteArray part = f.read(64 << 20);
        d = from + part.size();
        ParseJoins(part, games);
        newest = std::max(newest, t);
        changed = true;
    }
    std::sort(games.begin(), games.end(), [](const RecentGame& a, const RecentGame& b) { return a.lastTime > b.lastTime; });
    if (games.size() > 12) games.resize(12);
    mark = newest;
    return changed;
}

static QString CleanName(const QString& in) {   // without emoji (the window's font has none)
    QString out;
    for (int i = 0; i < in.size(); i++) {
        QChar c = in[i];
        if (c.isSurrogate()) continue;
        ushort u = c.unicode();
        if ((u >= 0x2600 && u <= 0x27BF) || (u >= 0x2B00 && u <= 0x2BFF) || u == 0xFE0F || u == 0x200D || u == 0x20E3) continue;
        out += c;
    }
    out = out.simplified();
    for (const char* e : {"[] ", "() ", "[ ] "})
        if (out.startsWith(e)) out = out.mid(int(strlen(e)));
    return out.isEmpty() ? QString("?") : out;
}

static QString Ago(qint64 t) {
    qint64 d = std::max<qint64>(0, QDateTime::currentSecsSinceEpoch() - t);
    if (d < 90) return QT("adesso", "just now");
    if (d < 3600) return QString::asprintf(TR("%d minuti fa", "%d minutes ago"), int(d / 60));
    if (d < 7200) return QT("un'ora fa", "an hour ago");
    if (d < 86400) return QString::asprintf(TR("%d ore fa", "%d hours ago"), int(d / 3600));
    if (d < 2 * 86400) return QT("ieri", "yesterday");
    return QString::asprintf(TR("%d giorni fa", "%d days ago"), int(d / 86400));
}

static bool JoinRoblox(qint64 place, const QString& job) {
    QString url = QString("roblox://experiences/start?placeId=%1").arg(place);
    if (!job.isEmpty()) url += "&gameInstanceId=" + job;
    // Sober directly when it is there (works even if the roblox:// link is not set up), else the desktop's handler
    if (QProcess::startDetached("flatpak", {"run", "org.vinegarhq.Sober", url})) return true;
    return QDesktopServices::openUrl(QUrl(url));
}

// ---------------------------------------------------------------- the update log ("What's new")
// Every version, newest first, in the language in use (changelog.inc, written by i18n/make.py from i18n/changelog.txt).
// Opens from the window's button, and by itself once after an update.
#include "changelog.inc"
static QString ChangesSeenPath() { return DataDir() + "/changes-seen"; }
static void MarkChangesSeen() {
    QDir().mkpath(DataDir());
    QSaveFile f(ChangesSeenPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QByteArray::number(SB_BUILD) + "\n");
        f.commit();
    }
}
static QString ChangesHtml() {
    QStringList lines = Q(kChangelog[std::clamp(g_lang, 1, 9) - 1]).split('\n');
    QString h;
    bool inList = false, first = true;
    for (QString l : lines) {
        if (l.isEmpty()) continue;
        bool point = l.startsWith(QString::fromUtf8("\u2022 "));
        if (point) {
            if (!inList) h += "<ul style=\"margin-top:0px; margin-bottom:0px; -qt-list-indent:1\">";
            inList = true;
            h += "<li style=\"margin-bottom:5px\">" + l.mid(2).toHtmlEscaped() + "</li>";
        } else {
            if (inList) h += "</ul>";
            inList = false;
            h += QString("<p style=\"margin-top:%1px; margin-bottom:4px\"><span style=\"color:#6800d6; font-weight:bold; "
                         "font-size:large\">%2</span></p>").arg(first ? 0 : 14).arg(l.toHtmlEscaped());
            first = false;
        }
    }
    if (inList) h += "</ul>";
    return h;
}
static QDialog* ShowChanges(QWidget* parent) {
    MarkChangesSeen();
    auto* d = new QDialog(nullptr);   // not a child: the window's galaxy style stays out of it
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowIcon(parent->windowIcon());
    d->setWindowTitle("SecretBlox: " + QT("cronologia degli aggiornamenti", "update log"));
    auto* v = new QVBoxLayout(d);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto* head = new QLabel(QString::asprintf(TR("Tutte le versioni, dalla più nuova. Tu hai la %s.",
                                                 "Every version, newest first. You have %s."), VERSION));
    QFont b = head->font();
    b.setBold(true);
    head->setFont(b);
    head->setWordWrap(true);
    v->addWidget(head);
    auto* text = new QTextBrowser();
    text->setOpenLinks(false);
    text->setFrameShape(QFrame::NoFrame);
    text->setHtml(ChangesHtml());
    v->addWidget(text, 1);
    auto* row = new QHBoxLayout();
    row->addStretch(1);
    auto* close = new QPushButton(QT("Chiudi", "Close"));
    close->setDefault(true);
    QObject::connect(close, &QPushButton::clicked, d, &QDialog::close);
    row->addWidget(close);
    v->addLayout(row);
    d->resize(700, 640);
    d->move(parent->geometry().center() - QPoint(350, 320));
    d->show();
    close->setFocus();
    return d;
}

// ---------------------------------------------------------------- the look: galaxy (a still picture behind the window,
// dark see-through panels, light text), classic (the system's look) or classic dark (the same window in dark colours).
// Kept in ~/.local/share/secretblox/gui.ini.
static bool g_galaxy = true, g_dark = false;
static QString g_origStyle;   // the desktop's own widget style and colours, put back when leaving the dark look
static QPalette g_origPalette;
static QString GuiIniPath() { return DataDir() + "/gui.ini"; }
static void LoadLook() {
    QSettings s(GuiIniPath(), QSettings::IniFormat);
    QString t = s.value("theme", "galaxy").toString();
    g_dark = t == "dark";
    g_galaxy = !g_dark && t != "classic";
}
static void SaveLook(int look) {   // 0 galaxy, 1 classic, 2 classic dark
    QDir().mkpath(DataDir());
    QSettings s(GuiIniPath(), QSettings::IniFormat);
    s.setValue("theme", look == 0 ? "galaxy" : look == 2 ? "dark" : "classic");
}
static QPalette DarkPalette() {
    QPalette p;
    auto set = [&p](QPalette::ColorRole r, const char* c, const char* disabled = nullptr) {
        p.setColor(QPalette::All, r, QColor(c));
        if (disabled) p.setColor(QPalette::Disabled, r, QColor(disabled));
    };
    set(QPalette::Window, "#1e1b24");
    set(QPalette::WindowText, "#ececf1", "#6f6a7a");
    set(QPalette::Base, "#16141c");
    set(QPalette::AlternateBase, "#221f2a");
    set(QPalette::Text, "#ececf1", "#6f6a7a");
    set(QPalette::Button, "#2c2836");
    set(QPalette::ButtonText, "#ececf1", "#6f6a7a");
    set(QPalette::BrightText, "#ffffff");
    set(QPalette::Highlight, "#7f00ff", "#3a3546");
    set(QPalette::HighlightedText, "#ffffff");
    set(QPalette::ToolTipBase, "#2c2836");
    set(QPalette::ToolTipText, "#ececf1");
    set(QPalette::PlaceholderText, "#8a8496");
    set(QPalette::Link, "#b388ff");
    set(QPalette::Light, "#3a3546");
    set(QPalette::Midlight, "#332e3e");
    set(QPalette::Mid, "#2a2632");
    set(QPalette::Dark, "#141218");
    set(QPalette::Shadow, "#0a090c");
    return p;
}
static QImage LoadArt(const QString& name) {   // installed next to the banner, or next to the program
    QImage img(DataDir() + "/" + name);
    if (img.isNull()) img.load(QCoreApplication::applicationDirPath() + "/icone/" + name);
    if (img.isNull()) img.load(QCoreApplication::applicationDirPath() + "/../icone/" + name);
    return img;
}
static const char* kGalaxyStyle = R"(
#sbWindow { color: #efe8ff; }
#sbWindow QLabel, #sbWindow QCheckBox { color: #efe8ff; background: transparent; }
#sbWindow QGroupBox {
    color: #ffffff; font-weight: bold;
    background: rgba(14, 5, 34, 200); border: 1px solid rgba(185, 140, 255, 120); border-radius: 12px;
    margin-top: 0px; padding: 30px 6px 6px 6px;
}
#sbWindow QGroupBox::title { subcontrol-origin: padding; subcontrol-position: top left; left: 14px; top: 8px; }
#sbWindow QPushButton {
    color: #ffffff; background: rgba(255, 255, 255, 26); border: 1px solid rgba(195, 160, 255, 150);
    border-radius: 8px; padding: 5px 14px;
}
#sbWindow QPushButton:hover { background: rgba(170, 110, 255, 70); }
#sbWindow QPushButton:pressed { background: rgba(127, 0, 255, 140); }
#sbWindow QPushButton:disabled { color: rgba(255, 255, 255, 90); border-color: rgba(195, 160, 255, 60); }
#sbWindow QPushButton[main="true"] { background: #7f00ff; border-color: #b388ff; }
#sbWindow QPushButton[main="true"]:hover { background: #9333ff; }
#sbWindow QPushButton[main="true"]:disabled { background: rgba(127, 0, 255, 80); }
#sbWindow QComboBox {
    color: #ffffff; background: rgba(8, 3, 22, 210); border: 1px solid rgba(195, 160, 255, 150);
    border-radius: 6px; padding: 3px 8px;
}
#sbWindow QComboBox::drop-down { border: none; width: 22px; }
#sbWindow QComboBox::down-arrow { image: url(@ARROW@); width: 10px; height: 6px; }
#sbWindow QComboBox QAbstractItemView {
    color: #ffffff; background: #1b0b35; selection-background-color: #7f00ff; border: 1px solid #5c2fa8;
}
#sbWindow QTreeWidget {
    color: #ffffff; background: rgba(8, 3, 22, 210); border: 1px solid rgba(195, 160, 255, 120); border-radius: 6px;
    selection-background-color: #7f00ff;
}
#sbWindow QHeaderView::section {
    color: #ffffff; background: rgba(90, 40, 160, 200); border: none; padding: 4px 6px;
}
#sbWindow QCheckBox::indicator {
    width: 15px; height: 15px; border: 1px solid #c9a8ff; border-radius: 4px; background: rgba(8, 3, 22, 200);
}
#sbWindow QCheckBox::indicator:checked { background: #7f00ff; image: url(@CHECK@); border-color: #e2d0ff; }
#sbWindow QSlider::groove:horizontal { height: 4px; background: rgba(255, 255, 255, 70); border-radius: 2px; }
#sbWindow QSlider::sub-page:horizontal { background: #9b4dff; border-radius: 2px; }
#sbWindow QSlider::handle:horizontal {
    width: 14px; margin: -6px 0; border-radius: 7px; background: #e9ddff; border: 1px solid #7f00ff;
}
)";

// The style sheet with its two little pictures (the combo boxes' arrow and the check mark), drawn once at 4x into
// ~/.local/share/secretblox/ui so they stay sharp on any screen.
static QString GalaxyStyle() {
    QString dir = DataDir() + "/ui";
    QDir().mkpath(dir);
    QString arrow = dir + "/arrow.png", check = dir + "/check.png";
    if (!QFile::exists(arrow)) {
        QImage a(40, 24, QImage::Format_ARGB32_Premultiplied);
        a.fill(Qt::transparent);
        QPainter p(&a);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath t;
        t.moveTo(2, 3);
        t.lineTo(38, 3);
        t.lineTo(20, 22);
        t.closeSubpath();
        p.fillPath(t, QColor(222, 205, 255));
        p.end();
        a.save(arrow);
    }
    if (!QFile::exists(check)) {
        QImage c(60, 60, QImage::Format_ARGB32_Premultiplied);
        c.fill(Qt::transparent);
        QPainter p(&c);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::white, 8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({QPointF(13, 31), QPointF(25, 43), QPointF(47, 17)}));
        p.end();
        c.save(check);
    }
    return QString(kGalaxyStyle).replace("@ARROW@", arrow).replace("@CHECK@", check);
}
// classic dark: only the check boxes need help (Qt's own are hard to see on dark grey)
static QString DarkStyle() {
    GalaxyStyle();   // makes the check mark picture
    return QString("#sbWindow QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #8a8496; border-radius: 3px;"
                   " background: #16141c; }"
                   "#sbWindow QCheckBox::indicator:checked { background: #7f00ff; border-color: #b388ff; image: url(%1); }")
        .arg(DataDir() + "/ui/check.png");
}

// ---------------------------------------------------------------- widgets
class Banner : public QWidget {
  public:
    QImage img;
    explicit Banner(QWidget* p) : QWidget(p) {
        img = LoadArt("banner.png");
        setMinimumHeight(84);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return QSize(1000, 100); }
    int heightForWidth(int w) const override { return w / 10; }
    bool hasHeightForWidth() const override { return true; }
    void resizeEvent(QResizeEvent*) override { setFixedHeight(std::max(84, width() / 10)); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (!img.isNull() && g_galaxy) {   // over the galaxy: the bottom of the picture fades into it
            QRect src(0, 0, img.width(), std::min(img.height(), img.width() * height() / width()));
            QImage part(size(), QImage::Format_ARGB32_Premultiplied);
            part.fill(Qt::transparent);
            QPainter q(&part);
            q.setRenderHint(QPainter::SmoothPixmapTransform);
            q.drawImage(rect(), img, src);
            q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QLinearGradient fade(0, height() * 0.55, 0, height());
            fade.setColorAt(0, QColor(0, 0, 0, 255));
            fade.setColorAt(1, QColor(0, 0, 0, 0));
            q.fillRect(rect(), fade);
            q.end();
            p.drawImage(0, 0, part);
        } else if (!img.isNull()) {   // the picture fills the width; cut at the bottom if the banner is lower
            QRect src(0, 0, img.width(), std::min(img.height(), img.width() * height() / width()));
            p.drawImage(rect(), img, src);
        } else {
            p.fillRect(rect(), QColor(30, 8, 60));
        }
        QFont f = font();
        f.setBold(true);
        f.setPixelSize(int(height() * 0.42));
        QPainterPath path;
        QFontMetrics fm(f);
        int x = width() * 132 / 1200, y = (height() + fm.ascent() - fm.descent()) / 2;
        path.addText(x, y, f, "SecretBlox");
        p.translate(2, 3);
        p.fillPath(path, QColor(18, 0, 36, 200));
        p.translate(-2, -3);
        p.strokePath(path, QPen(QColor(127, 0, 255), height() * 0.035));
        p.fillPath(path, QColor(235, 225, 255));
    }
};

class Tile : public QToolButton {
  public:
    std::function<void()> onDouble;
    using QToolButton::QToolButton;
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (onDouble) onDouble();
        QToolButton::mouseDoubleClickEvent(e);
    }
};

// A name in at most two lines of the given width (cut with "..." at the end of the second)
static QString TwoLines(const QFontMetrics& fm, const QString& text, int width) {
    QStringList words = text.split(' ', Qt::SkipEmptyParts);
    QString first;
    int i = 0;
    for (; i < words.size(); i++) {
        QString t = first.isEmpty() ? words[i] : first + " " + words[i];
        if (fm.horizontalAdvance(t) > width) break;
        first = t;
    }
    if (first.isEmpty()) return fm.elidedText(text, Qt::ElideRight, width);   // one long word
    if (i >= words.size()) return first;
    return first + "\n" + fm.elidedText(QStringList(words.mid(i)).join(' '), Qt::ElideRight, width);
}

static QPixmap RoundIcon(const QImage& img, int size, qreal dpr) {
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), size * 0.18, size * 0.18);
    p.setClipPath(clip);
    if (img.isNull()) {
        p.fillRect(QRect(0, 0, size, size), QColor(70, 20, 120));
        p.setPen(QColor(230, 210, 255));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(size / 2);
        p.setFont(f);
        p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, "?");
    } else {
        p.drawImage(QRect(0, 0, size, size), img);
    }
    return pm;
}

// ---------------------------------------------------------------- the window
class Window : public QWidget {
  public:
    Config cfg;
    QNetworkAccessManager net;
    std::vector<RecentGame> recent;
    qint64 recentMark = 0;
    std::vector<ServerInfo> servers;
    int sel = 0, srvSerial = 0;
    QString updVersion, updNotes;
    int updBuild = 0;
    bool updating = false;

    // launcher
    QList<Tile*> tiles;
    QButtonGroup* tileGroup = nullptr;
    QLabel *noGames = nullptr, *lastPlayed = nullptr, *srvLabel = nullptr;
    QPushButton *playBtn = nullptr, *rejoinBtn = nullptr, *joinBtn = nullptr, *refreshBtn = nullptr;
    QComboBox* sortCombo = nullptr;
    QTreeWidget* srvList = nullptr;
    // left
    QCheckBox *blurOn = nullptr, *autostart = nullptr, *updCheck = nullptr;
    QSlider* amount = nullptr;
    QLabel *amountTxt = nullptr, *status = nullptr, *versionTxt = nullptr;
    QComboBox *modeCombo = nullptr, *langCombo = nullptr;
    QPushButton* updateBtn = nullptr;
    // right
    QComboBox* profile = nullptr;
    QList<QComboBox*> opts;
    QCheckBox *voxel = nullptr, *sky = nullptr;
    QLabel* optStatus = nullptr;
    QLabel* hw = nullptr;
    QTimer statusTimer, updTimer;
    QImage galaxy;
    QPixmap galaxyScaled;

    void paintEvent(QPaintEvent*) override {   // galaxy look: the picture fills the window (cut, never stretched)
        if (!g_galaxy) return;
        QPainter p(this);
        if (galaxy.isNull()) {
            p.fillRect(rect(), QColor(20, 6, 40));
            return;
        }
        QSize want = size() * devicePixelRatioF();
        if (galaxyScaled.size() != want) {
            QImage cover = galaxy.scaled(want, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            cover = cover.copy((cover.width() - want.width()) / 2, (cover.height() - want.height()) / 2, want.width(),
                               want.height());
            galaxyScaled = QPixmap::fromImage(cover);
            galaxyScaled.setDevicePixelRatio(devicePixelRatioF());
        }
        p.drawPixmap(0, 0, galaxyScaled);
    }

    Window() {
        setWindowTitle("SecretBlox (alpha)");
        setObjectName("sbWindow");
        LoadLook();
        if (g_dark) {   // classic dark: Qt's plain style in dark colours
            if (QApplication::style()->name().compare("fusion", Qt::CaseInsensitive))
                QApplication::setStyle(QStyleFactory::create("Fusion"));
            QApplication::setPalette(DarkPalette());   // the whole program (also the update log window)
            setStyleSheet(DarkStyle());
        } else if (!g_origStyle.isEmpty() && QApplication::style()->name() != g_origStyle) {
            QApplication::setStyle(QStyleFactory::create(g_origStyle));
            QApplication::setPalette(g_origPalette);
        }
        if (g_galaxy) {
            galaxy = LoadArt("galaxy.jpg");
            setStyleSheet(GalaxyStyle());
        }
        QIcon icon = QIcon::fromTheme("secretblox");
        if (icon.isNull()) icon = QIcon(Home() + "/.local/share/icons/hicolor/256x256/apps/secretblox.png");
        setWindowIcon(icon);
        cfg.load();
        const bool usedBefore = QFile::exists(RecentPath());   // this window was opened before (it writes recent.txt)
        g_lang = LangFromCode(cfg.get("language", "auto").toStdString());
        if (!g_lang) g_lang = LangFromCode(QLocale::system().name().toStdString());
        if (!g_lang) g_lang = 2;
        build();
        LoadRecent(recent, recentMark);
        ScanLogs(recent, recentMark);
        SaveRecent(recent, recentMark);
        refreshLauncher();
        fetchMeta();
        requestServers();
        connect(&statusTimer, &QTimer::timeout, this, [this] { pollStatus(); scanAgain(); });
        statusTimer.start(3000);
        pollStatus();
        connect(&updTimer, &QTimer::timeout, this, [this] { checkUpdate(); });
        updTimer.start(30 * 60 * 1000);   // a new version shows up while the window is open
        QTimer::singleShot(500, this, [this] { checkUpdate(); });
        // just updated (the window was used before this version): what is new, once
        QFile seen(ChangesSeenPath());
        int seenBuild = seen.open(QIODevice::ReadOnly) ? seen.readAll().trimmed().toInt() : -1;
        if (seenBuild < 0 && !usedBefore) MarkChangesSeen();   // a new install
        else if (seenBuild < SB_BUILD) QTimer::singleShot(700, this, [this] { ShowChanges(this); });
    }

    // ---- layout
    void build() {
        auto* outer = new QVBoxLayout(this);
        outer->setSizeConstraint(QLayout::SetMinimumSize);   // never smaller than what the texts need
        outer->setContentsMargins(0, 0, 0, 10);
        outer->setSpacing(10);
        outer->addWidget(new Banner(this));
        auto* body = new QVBoxLayout();
        body->setContentsMargins(12, 0, 12, 0);
        body->setSpacing(10);
        outer->addLayout(body);
        body->addWidget(buildLauncher());
        auto* cols = new QHBoxLayout();
        cols->setSpacing(12);
        body->addLayout(cols);
        auto* left = new QVBoxLayout();
        left->setSpacing(10);
        cols->addLayout(left, 4);
        left->addWidget(buildBlur());
        left->addWidget(buildGeneral());
        left->addStretch(1);
        auto* bottom = new QHBoxLayout();
        updateBtn = new QPushButton(QT("Aggiorna", "Update"));
        QFont b = updateBtn->font();
        b.setBold(true);
        updateBtn->setFont(b);
        updateBtn->setProperty("main", true);
        updateBtn->hide();
        connect(updateBtn, &QPushButton::clicked, this, [this] { startUpdate(); });
        auto* changes = new QPushButton(QT("Novità", "What's new"));
        connect(changes, &QPushButton::clicked, this, [this] { ShowChanges(this); });
        auto* close = new QPushButton(QT("Chiudi", "Close"));
        connect(close, &QPushButton::clicked, this, [this] { this->close(); });
        bottom->addWidget(updateBtn);
        bottom->addWidget(changes);
        bottom->addStretch(1);
        bottom->addWidget(close);
        left->addLayout(bottom);
        auto* right = new QVBoxLayout();
        right->setSpacing(10);
        right->addWidget(buildOptimization(), 1);
        right->addWidget(buildUpdates());
        cols->addLayout(right, 6);
        updateVersionLine();
    }

    static QGroupBox* Group(const QString& title) {
        auto* g = new QGroupBox(title);
        QFont f = g->font();
        f.setBold(true);
        g->setFont(f);
        return g;
    }
    static void Plain(QWidget* w) {   // children of a bold group box: normal weight
        QFont f = w->font();
        f.setBold(false);
        w->setFont(f);
    }
    static QLabel* Text(const QString& t) {
        auto* l = new QLabel(t);
        l->setWordWrap(true);
        Plain(l);
        return l;
    }

    QWidget* buildLauncher() {
        auto* g = Group(QT("Gioca  (gli ultimi giochi a cui hai giocato)", "Play  (the last games you played)"));
        g->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto* h = new QHBoxLayout(g);
        auto* left = new QVBoxLayout();
        auto* row = new QHBoxLayout();
        row->setSpacing(6);
        tileGroup = new QButtonGroup(this);
        tileGroup->setExclusive(true);
        for (int i = 0; i < 6; i++) {
            auto* t = new Tile();
            Plain(t);
            t->setCheckable(true);
            t->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            t->setIconSize(QSize(72, 72));
            t->setFixedSize(96, 128);
            t->setAutoRaise(true);
            t->setStyleSheet(g_galaxy ? "QToolButton{border-radius:10px;padding:4px;color:#efe8ff;background:transparent;}"
                                        "QToolButton:hover{background:rgba(170,110,255,50);}"
                                        "QToolButton:checked{background:rgba(127,0,255,110);border:2px solid #b388ff;"
                                        "font-weight:bold;color:#ffffff;}"
                             : g_dark ? "QToolButton{border-radius:10px;padding:4px;} QToolButton:checked{background:#3a2c5a;"
                                        "border:2px solid #9b6dff;font-weight:bold;color:#ffffff;}"
                                      : "QToolButton{border-radius:10px;padding:4px;} QToolButton:checked{background:#f3ecff;"
                                        "border:2px solid #7f00ff;font-weight:bold;}");
            t->onDouble = [this, i] { if (i < (int)recent.size()) play(i, false); };
            tileGroup->addButton(t, i);
            tiles << t;
            row->addWidget(t);
        }
        row->addStretch(1);
        connect(tileGroup, &QButtonGroup::idClicked, this, [this](int i) { select(i); });
        noGames = Text(QT("Qui compariranno gli ultimi giochi a cui hai giocato su Roblox (anche con Froststrap e Bloxstrap). "
                          "Entra in un gioco e poi torna qui: potrai rientrarci con un clic e scegliere il server.",
                          "The last games you played on Roblox will show up here (also with Froststrap and Bloxstrap). "
                          "Join a game, then come back: you can play it again with one click and pick the server."));
        noGames->setMinimumHeight(128);
        left->addLayout(row);
        left->addWidget(noGames);
        auto* btns = new QHBoxLayout();
        playBtn = new QPushButton(QT("Gioca", "Play"));
        QFont b = playBtn->font();
        b.setBold(true);
        playBtn->setFont(b);
        playBtn->setProperty("main", true);
        rejoinBtn = new QPushButton(QT("Ultimo server", "Last server"));
        Plain(rejoinBtn);
        lastPlayed = Text("");
        connect(playBtn, &QPushButton::clicked, this, [this] { play(sel, false); });
        connect(rejoinBtn, &QPushButton::clicked, this, [this] { play(sel, true); });
        btns->addWidget(playBtn);
        btns->addWidget(rejoinBtn);
        btns->addWidget(lastPlayed, 1);
        left->addLayout(btns);
        h->addLayout(left, 3);

        auto* right = new QVBoxLayout();
        auto* top = new QHBoxLayout();
        srvLabel = new QLabel(QT("Server", "Servers"));
        sortCombo = new QComboBox();
        Plain(sortCombo);
        sortCombo->addItems({QT("Ping più basso", "Lowest ping"), QT("Più giocatori", "Most players"),
                             QT("Meno giocatori", "Fewest players")});
        sortCombo->setCurrentIndex(std::clamp(cfg.num("server_sort", 0), 0, 2));
        connect(sortCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
            cfg.load();
            cfg.set("server_sort", QString::number(i));
            cfg.save();
            requestServers();
        });
        top->addWidget(srvLabel, 1);
        top->addWidget(sortCombo);
        right->addLayout(top);
        srvList = new QTreeWidget();
        Plain(srvList);
        srvList->setRootIsDecorated(false);
        srvList->setColumnCount(3);
        srvList->setHeaderLabels({QT("Giocatori", "Players"), QT("Ping medio", "Average ping"), "FPS"});
        srvList->setFixedHeight(128);
        srvList->setColumnWidth(0, 110);
        srvList->setColumnWidth(1, 120);
        connect(srvList, &QTreeWidget::itemDoubleClicked, this, [this] { joinSelected(); });
        right->addWidget(srvList, 1);
        auto* rb = new QHBoxLayout();
        joinBtn = new QPushButton(QT("Entra nel server", "Join server"));
        QFont jb = joinBtn->font();
        jb.setBold(true);
        joinBtn->setFont(jb);
        refreshBtn = new QPushButton(QT("Aggiorna lista", "Refresh list"));
        Plain(refreshBtn);
        connect(joinBtn, &QPushButton::clicked, this, [this] { joinSelected(); });
        connect(refreshBtn, &QPushButton::clicked, this, [this] { requestServers(); });
        rb->addWidget(joinBtn);
        rb->addStretch(1);
        rb->addWidget(refreshBtn);
        right->addLayout(rb);
        h->addLayout(right, 2);
        return g;
    }

    QWidget* buildBlur() {
        auto* g = Group("Motion blur  (beta)");
        auto* v = new QVBoxLayout(g);
        blurOn = new QCheckBox(QT("Motion blur in Sober (beta)", "Motion blur in Sober (beta)"));
        Plain(blurOn);
        blurOn->setChecked(cfg.num("enabled", 0) != 0);
        connect(blurOn, &QCheckBox::toggled, this, [this](bool on) { run({on ? "--on" : "--off"}); });
        v->addWidget(blurOn);
        auto* warn = Text(QT("Beta: con pochi FPS può dare problemi visivi. Consigliati almeno 120 FPS.",
                             "Beta: with low FPS it can glitch the picture. At least 120 FPS recommended."));
        warn->setStyleSheet(g_galaxy || g_dark ? "color:#ffb36b;" : "color:#b04800;");
        v->addWidget(warn);
        auto* row = new QHBoxLayout();
        auto* lab = Text(QT("Lunghezza scia", "Trail length"));
        lab->setWordWrap(false);
        amount = new QSlider(Qt::Horizontal);
        amount->setRange(25, 400);
        amount->setSingleStep(25);
        amount->setPageStep(50);
        amount->setTickInterval(25);
        amount->setTickPosition(QSlider::TicksBelow);
        amount->setValue(std::clamp(cfg.num("blur_amount", 200), 25, 400));
        amountTxt = new QLabel(QString("%1%").arg(amount->value()));
        amountTxt->setMinimumWidth(48);
        connect(amount, &QSlider::valueChanged, this, [this](int x) { amountTxt->setText(QString("%1%").arg(x)); });
        connect(amount, &QSlider::sliderReleased, this, [this] { run({"--amount", QString::number(amount->value())}); });
        row->addWidget(lab);
        row->addWidget(amount, 1);
        row->addWidget(amountTxt);
        v->addLayout(row);
        auto* mrow = new QHBoxLayout();
        auto* ml = Text(QT("Dove", "Where"));
        ml->setWordWrap(false);
        modeCombo = new QComboBox();
        Plain(modeCombo);
        modeCombo->addItems({QT("Dentro Sober (consigliato)", "Inside Sober (recommended)"),
                             QT("Finestra sopra il gioco", "Window over the game")});
        modeCombo->setCurrentIndex(cfg.get("mode", "vulkan") == "overlay" ? 1 : 0);
        connect(modeCombo, QOverload<int>::of(&QComboBox::activated), this,
                [this](int i) { run({"--mode", i ? "overlay" : "vulkan"}); });
        mrow->addWidget(ml);
        mrow->addWidget(modeCombo, 1);
        v->addLayout(mrow);
        status = Text("");
        status->setMinimumHeight(72);
        status->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        v->addWidget(status);
        return g;
    }

    QWidget* buildGeneral() {
        auto* g = Group(QT("Generale", "General"));
        auto* v = new QVBoxLayout(g);
        autostart = new QCheckBox(QT("Avvia SecretBlox quando accedi", "Start SecretBlox when you log in"));
        Plain(autostart);
        autostart->setChecked(AutostartOn());
        connect(autostart, &QCheckBox::toggled, this, [this](bool on) { SetAutostart(on); });
        v->addWidget(autostart);
        auto* row = new QHBoxLayout();
        auto* l = Text(QT("Lingua", "Language"));
        l->setWordWrap(false);
        langCombo = new QComboBox();
        Plain(langCombo);
        langCombo->addItem(QT("Come il sistema", "Like the system"));
        for (int i = 1; i < 10; i++) langCombo->addItem(Q(kLangNames[i]));
        langCombo->setCurrentIndex(LangFromCode(cfg.get("language", "auto").toStdString()));
        connect(langCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
            run({"--language", kLangCodes[i]});
            QTimer::singleShot(400, this, [this] { reopen(); });
        });
        row->addWidget(l);
        row->addWidget(langCombo, 1);
        v->addLayout(row);
        auto* lrow = new QHBoxLayout();
        auto* ll = Text(QT("Aspetto", "Look"));
        ll->setWordWrap(false);
        auto* look = new QComboBox();
        Plain(look);
        look->addItems({QT("Galassia", "Galaxy"), QT("Classico", "Classic"), QT("Classico (scuro)", "Classic (dark)")});
        const int cur = g_galaxy ? 0 : g_dark ? 2 : 1;
        look->setCurrentIndex(cur);
        connect(look, QOverload<int>::of(&QComboBox::activated), this, [this, cur](int i) {
            if (i == cur) return;
            SaveLook(i);
            QTimer::singleShot(100, this, [this] { reopen(); });
        });
        l->setMinimumWidth(std::max(l->sizeHint().width(), ll->sizeHint().width()));
        ll->setMinimumWidth(l->minimumWidth());
        lrow->addWidget(ll);
        lrow->addWidget(look, 1);
        v->addLayout(lrow);
        return g;
    }

    QWidget* buildUpdates() {
        auto* g = Group(QT("Aggiornamenti", "Updates"));
        auto* v = new QVBoxLayout(g);
        updCheck = new QCheckBox(QT("Avvisami quando esce una nuova versione", "Tell me when a new version comes out"));
        Plain(updCheck);
        updCheck->setChecked(cfg.num("update_check", 1) != 0);
        connect(updCheck, &QCheckBox::toggled, this, [this](bool on) {
            run({"--set", QString("update_check=%1").arg(on ? 1 : 0)});
            if (on) checkUpdate();
        });
        v->addWidget(updCheck);
        versionTxt = Text("");
        versionTxt->setMinimumHeight(36);
        versionTxt->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        v->addWidget(versionTxt);
        return g;
    }

    struct OptRow { const char *it, *en, *key; std::vector<std::pair<const char*, const char*>> items; };
    std::vector<OptRow> optRows() const {
        return {
            {"Dettaglio grafico", "Graphics detail", "detail",
             {{"Automatico", "Automatic"}, {"Basso (+FPS)", "Low (+FPS)"}, {"Medio", "Medium"}, {"Alto", "High"}, {"Massimo", "Highest"}}},
            {"Texture", "Textures", "textures",
             {{"Automatiche", "Automatic"}, {"Basse", "Low"}, {"Medie", "Medium"}, {"Alte", "High"}, {"Massime", "Highest"}}},
            {"Erba", "Grass", "grass",
             {{"Automatica", "Automatic"}, {"Come nel gioco", "As in the game"}, {"Ferma", "Still"}, {"Niente erba (+FPS)", "No grass (+FPS)"}}},
            {"Anti-aliasing", "Anti-aliasing", "msaa", {{"Automatico", "Automatic"}, {"Spento (+FPS)", "Off (+FPS)"}, {"2x", "2x"}, {"4x", "4x"}}},
            {"Distanza dettagli", "Detail distance", "lod",
             {{"Automatica", "Automatic"}, {"Vicina (+FPS)", "Near (+FPS)"}, {"Media", "Medium"}, {"Lontana (+dettagli)", "Far (+detail)"}}},
            {"Motore grafico", "Graphics engine", "renderer", {{"Automatico", "Automatic"}, {"Vulkan", "Vulkan"}, {"OpenGL", "OpenGL"}}},
        };
    }

    QWidget* buildOptimization() {
        auto* g = Group(QT("Ottimizzazione di Sober", "Sober optimization"));
        auto* v = new QVBoxLayout(g);
        hw = Text("");
        v->addWidget(hw);
        auto* prow = new QHBoxLayout();
        auto* pl = new QLabel(QT("Profilo", "Profile"));
        profile = new QComboBox();
        Plain(profile);
        profile->addItems({QT("Automatico", "Automatic"), QT("Qualità massima", "Max quality"), QT("Bilanciato", "Balanced"),
                           QT("Prestazioni massime", "Max performance"), QT("Non modificare Sober", "Leave Sober alone")});
        profile->setCurrentIndex(std::clamp(cfg.num("profile", 0), 0, 4));
        prow->addWidget(pl);
        prow->addWidget(profile, 1);
        prow->addStretch(1);
        v->addLayout(prow);
        v->addWidget(Text(QT("Sopra al profilo puoi scegliere tu (Automatico = decide il profilo):",
                             "On top of the profile you can choose (Automatic = the profile decides):")));
        auto* grid = new QGridLayout();
        grid->setHorizontalSpacing(10);
        auto rows = optRows();
        for (int i = 0; i < (int)rows.size(); i++) {
            auto* l = Text(QT(rows[i].it, rows[i].en));
            l->setWordWrap(false);
            auto* c = new QComboBox();
            Plain(c);
            for (auto& it : rows[i].items) c->addItem(QT(it.first, it.second));
            int cur = rows[i].key == std::string("renderer")
                          ? (cfg.get("renderer") == "vulkan" ? 1 : cfg.get("renderer") == "opengl" ? 2 : 0)
                          : std::clamp(cfg.num(rows[i].key, 0), 0, c->count() - 1);
            c->setCurrentIndex(cur);
            opts << c;
            grid->addWidget(l, i / 2, (i % 2) * 2);
            grid->addWidget(c, i / 2, (i % 2) * 2 + 1);
        }
        grid->setColumnStretch(1, 1);
        grid->setColumnStretch(3, 1);
        v->addLayout(grid);
        auto* checks = new QHBoxLayout();
        voxel = new QCheckBox(QT("Luce più semplice (+FPS)", "Simpler lighting (+FPS)"));
        sky = new QCheckBox(QT("Cielo grigio semplice (+FPS)", "Plain grey sky (+FPS)"));
        Plain(voxel);
        Plain(sky);
        voxel->setChecked(cfg.num("voxel", 0) != 0);
        sky->setChecked(cfg.num("sky", 0) != 0);
        checks->addWidget(voxel);
        checks->addWidget(sky);
        checks->addStretch(1);
        v->addLayout(checks);
        v->addWidget(Text(QT("Solo FastFlag permesse da Roblox: nessun rischio di ban, e le tue FastFlag restano dove sono. "
                             "Le scelte valgono dalla prossima volta che apri Roblox.",
                             "Only FastFlags allowed by Roblox: no ban risk, and your own FastFlags stay as they are. "
                             "Choices take effect the next time you open Roblox.")));
        optStatus = Text("");
        optStatus->setMinimumHeight(36);
        v->addWidget(optStatus);
        v->addStretch(1);
        auto* btns = new QHBoxLayout();
        auto* apply = new QPushButton(QT("Applica", "Apply"));
        QFont ab = apply->font();
        ab.setBold(true);
        apply->setFont(ab);
        apply->setDefault(true);
        auto* autoAll = new QPushButton(QT("Tutto automatico", "All automatic"));
        auto* restore = new QPushButton(QT("Ripristina originali", "Restore originals"));
        Plain(autoAll);
        Plain(restore);
        connect(apply, &QPushButton::clicked, this, [this] { applyOptions(); });
        connect(autoAll, &QPushButton::clicked, this, [this] {
            profile->setCurrentIndex(0);
            for (auto* c : opts) c->setCurrentIndex(0);
            voxel->setChecked(false);
            sky->setChecked(false);
            optStatus->setText(QT("Tutto su automatico: premi Applica.", "All set to automatic: click Apply."));
        });
        connect(restore, &QPushButton::clicked, this, [this] {
            run({"--restore"});
            cfg.load();
            profile->setCurrentIndex(4);
            for (auto* c : opts) c->setCurrentIndex(0);
            voxel->setChecked(false);
            sky->setChecked(false);
            optStatus->setText(QT("FastFlag originali di Sober ripristinate.", "Sober's original FastFlags restored."));
        });
        btns->addWidget(apply);
        btns->addWidget(autoAll);
        btns->addStretch(1);
        btns->addWidget(restore);
        v->addLayout(btns);
        return g;
    }

    // ---- the program
    void run(const QStringList& args) {
        auto* p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), p, [this, p] {
            p->deleteLater();
            pollStatus();
        });
        p->start(Program(), args);
    }
    void pollStatus() {
        auto* p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), p, [this, p](int code) {
            QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
            p->deleteLater();
            if (code != 0 || out.isEmpty()) {
                status->setText(QT("SecretBlox non è attivo: lo avvio...", "SecretBlox is not running: starting it..."));
                static bool started = false;
                if (!started) { started = true; QProcess::startDetached(Program(), {}); }
                return;
            }
            // the last line (profile, recommended one, graphics card) belongs to the optimization side
            QStringList lines = out.split('\n');
            QString prof;
            for (int i = lines.size() - 1; i >= 0; i--)
                if (lines[i].contains("(") && lines[i].contains(":") && i >= 2) { prof = lines.takeAt(i); break; }
            status->setText(lines.join('\n'));
            if (!prof.isEmpty()) hw->setText(prof);
        });
        p->start(Program(), {"--status"});
    }
    static bool AutostartOn() {
        QFile f(AutostartPath());
        if (!f.open(QIODevice::ReadOnly)) return false;
        return !QString::fromUtf8(f.readAll()).contains("Hidden=true");
    }
    void SetAutostart(bool on) {   // "Hidden=true" turns the entry off (the file stays, as the desktop's standard says)
        QFile f(AutostartPath());
        QString t;
        if (f.open(QIODevice::ReadOnly)) t = QString::fromUtf8(f.readAll());
        f.close();
        if (t.isEmpty())
            t = "[Desktop Entry]\nType=Application\nName=SecretBlox\nExec=\"" + Program() +
                "\"\nIcon=secretblox\nX-KDE-autostart-phase=2\nNoDisplay=true\n";
        t.remove(QRegularExpression("\nHidden=true\n?"));
        if (!t.endsWith('\n')) t += '\n';
        if (!on) t += "Hidden=true\n";
        QDir().mkpath(QFileInfo(AutostartPath()).path());
        QSaveFile out(AutostartPath());
        if (out.open(QIODevice::WriteOnly)) {
            out.write(t.toUtf8());
            out.commit();
        }
    }
    void applyOptions() {
        cfg.load();
        cfg.set("profile", QString::number(profile->currentIndex()));
        auto rows = optRows();
        for (int i = 0; i < (int)rows.size(); i++) {
            int x = opts[i]->currentIndex();
            if (rows[i].key == std::string("renderer")) cfg.set("renderer", x == 1 ? "vulkan" : x == 2 ? "opengl" : "auto");
            else cfg.set(rows[i].key, QString::number(x));
        }
        cfg.set("voxel", voxel->isChecked() ? "1" : "0");
        cfg.set("sky", sky->isChecked() ? "1" : "0");
        if (!cfg.save()) {
            optStatus->setText(QT("Non riesco a salvare le impostazioni.", "Cannot save the settings."));
            return;
        }
        run({"--set", "reload=1"});   // the program reads it again and writes Sober's FastFlags
        optStatus->setText(QT("Applicato. Vale dalla prossima volta che apri Sober.",
                              "Applied. It takes effect the next time you open Sober."));
    }
    void reopen() {   // a new language: the window is built again
        auto* w = new Window();
        w->move(pos());
        w->show();
        close();
        deleteLater();
    }

    // ---- launcher
    void refreshLauncher() {
        int n = std::min<int>((int)recent.size(), 6);
        if (sel >= n) sel = 0;
        for (int i = 0; i < 6; i++) {
            tiles[i]->setVisible(i < n);
            if (i >= n) continue;
            const RecentGame& g = recent[i];
            QString name = g.name.isEmpty() ? QString::asprintf(TR("Gioco %lld", "Game %lld"), (long long)(g.rootPlace ? g.rootPlace : g.lastPlace)) : g.name;
            tiles[i]->setIcon(QIcon(RoundIcon(QImage(IconPath(g.universe)), 72, devicePixelRatioF())));
            QFont bf = tiles[i]->font();
            bf.setBold(i == sel);
            tiles[i]->setText(TwoLines(QFontMetrics(bf), name, 86));
            tiles[i]->setToolTip(name);
            tiles[i]->setChecked(i == sel);
        }
        noGames->setVisible(n == 0);
        playBtn->setEnabled(n > 0);
        rejoinBtn->setEnabled(n > 0 && !recent[sel].job.isEmpty());
        joinBtn->setEnabled(n > 0);
        refreshBtn->setEnabled(n > 0);
        lastPlayed->setText(n ? QT("Ultima partita: ", "Last played: ") + Ago(recent[sel].lastTime) : QString());
    }
    void select(int i) {
        if (i < 0 || i >= (int)recent.size()) return;
        bool changed = i != sel;
        sel = i;
        refreshLauncher();
        if (changed) requestServers();
    }
    qint64 placeOf(const RecentGame& g) const { return g.rootPlace ? g.rootPlace : g.lastPlace; }
    void play(int i, bool lastServer) {
        if (i < 0 || i >= (int)recent.size()) return;
        const RecentGame& g = recent[i];
        bool ok = lastServer && !g.job.isEmpty() ? JoinRoblox(g.lastPlace, g.job) : JoinRoblox(placeOf(g), QString());
        lastPlayed->setText(ok ? QT("Apro Roblox...", "Opening Roblox...")
                               : QT("Non trovo Roblox (manca roblox://).", "Roblox not found (no roblox:// link)."));
    }
    void joinSelected() {
        if (recent.empty()) return;
        auto* it = srvList->currentItem();
        int i = it ? it->data(0, Qt::UserRole).toInt() : -1;
        if (i < 0 || i >= (int)servers.size()) {
            lastPlayed->setText(QT("Scegli prima un server nella lista.", "Pick a server in the list first."));
            return;
        }
        bool ok = JoinRoblox(placeOf(recent[sel]), servers[i].id);
        lastPlayed->setText(ok ? QT("Apro Roblox...", "Opening Roblox...")
                               : QT("Non trovo Roblox (manca roblox://).", "Roblox not found (no roblox:// link)."));
    }
    void scanAgain() {   // a game was joined while the window is open
        size_t before = recent.size();
        qint64 firstTime = recent.empty() ? 0 : recent[0].lastTime;
        if (!ScanLogs(recent, recentMark)) return;
        SaveRecent(recent, recentMark);
        refreshLauncher();
        if (recent.size() != before || (recent.size() && recent[0].lastTime != firstTime)) fetchMeta();
    }

    QNetworkReply* get(const QString& url) {
        QNetworkRequest r{QUrl(url)};
        r.setHeader(QNetworkRequest::UserAgentHeader, "SecretBlox/" VERSION);
        r.setTransferTimeout(20000);
        return net.get(r);
    }
    static QJsonArray Data(QNetworkReply* r) {
        return QJsonDocument::fromJson(r->readAll()).object().value("data").toArray();
    }
    RecentGame* find(qint64 universe) {
        for (auto& g : recent)
            if (g.universe == universe) return &g;
        return nullptr;
    }
    // games known only by their place get their game id first; then names, start places and icons
    void fetchMeta() {
        for (auto& g : recent) {
            if (g.universe) continue;
            qint64 place = g.lastPlace;
            auto* r = get(QString("https://apis.roblox.com/universes/v1/places/%1/universe").arg(place));
            connect(r, &QNetworkReply::finished, this, [this, r, place] {
                r->deleteLater();
                qint64 u = (qint64)QJsonDocument::fromJson(r->readAll()).object().value("universeId").toDouble();
                if (u <= 0) return;
                for (auto& x : recent)
                    if (!x.universe && x.lastPlace == place) x.universe = u;
                // the same game twice (once by place): keep the newest visit
                std::sort(recent.begin(), recent.end(), [](const RecentGame& a, const RecentGame& b) { return a.lastTime > b.lastTime; });
                std::vector<RecentGame> merged;
                for (auto& x : recent) {
                    bool dup = false;
                    for (auto& m : merged) dup |= m.universe && m.universe == x.universe;
                    if (!dup) merged.push_back(x);
                }
                recent = merged;
                SaveRecent(recent, recentMark);
                fetchMeta();
            });
            return;   // one at a time: the list changes
        }
        QStringList ids;
        for (auto& g : recent) ids << QString::number(g.universe);
        if (ids.isEmpty()) return;
        auto* r = get("https://games.roblox.com/v1/games?universeIds=" + ids.join(','));
        connect(r, &QNetworkReply::finished, this, [this, r] {
            r->deleteLater();
            for (const QJsonValue& v : Data(r)) {
                QJsonObject o = v.toObject();
                if (RecentGame* g = find((qint64)o.value("id").toDouble())) {
                    if (o.value("rootPlaceId").toDouble() > 0) g->rootPlace = (qint64)o.value("rootPlaceId").toDouble();
                    if (!o.value("name").toString().isEmpty()) g->name = CleanName(o.value("name").toString());
                }
            }
            SaveRecent(recent, recentMark);
            refreshLauncher();
        });
        QStringList need;
        for (auto& g : recent) {
            QFileInfo fi(IconPath(g.universe));
            if (!fi.exists() || fi.lastModified().secsTo(QDateTime::currentDateTime()) > 3 * 86400) need << QString::number(g.universe);
        }
        if (need.isEmpty()) return;
        auto* ri = get("https://thumbnails.roblox.com/v1/games/icons?universeIds=" + need.join(',') +
                       "&returnPolicy=PlaceHolder&size=150x150&format=Png&isCircular=false");
        connect(ri, &QNetworkReply::finished, this, [this, ri] {
            ri->deleteLater();
            QDir().mkpath(DataDir() + "/icone");
            for (const QJsonValue& v : Data(ri)) {
                QJsonObject o = v.toObject();
                qint64 id = (qint64)o.value("targetId").toDouble();
                QString url = o.value("imageUrl").toString();
                if (id <= 0 || o.value("state").toString() != "Completed" || !url.startsWith("https://")) continue;
                auto* img = get(url);
                connect(img, &QNetworkReply::finished, this, [this, img, id] {
                    img->deleteLater();
                    QByteArray png = img->readAll();
                    if (png.size() < 8 || png.mid(1, 3) != "PNG") return;
                    QSaveFile f(IconPath(id));
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write(png);
                        f.commit();
                    }
                    refreshLauncher();
                });
            }
        });
    }

    void requestServers() {
        srvList->clear();
        servers.clear();
        int serial = ++srvSerial;
        if (recent.empty()) {
            srvLabel->setText(QT("Server", "Servers"));
            return;
        }
        srvLabel->setText(QT("Cerco i server...", "Looking for servers..."));
        int sort = sortCombo->currentIndex();
        auto* r = get(QString("https://games.roblox.com/v1/games/%1/servers/Public?sortOrder=%2&excludeFullGames=true&limit=100")
                          .arg(placeOf(recent[sel]))
                          .arg(sort == 2 ? "Asc" : "Desc"));
        connect(r, &QNetworkReply::finished, this, [this, r, serial, sort] {
            r->deleteLater();
            if (serial != srvSerial) return;
            int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            servers.clear();
            if (code == 200)
                for (const QJsonValue& v : Data(r)) {
                    QJsonObject o = v.toObject();
                    ServerInfo s;
                    s.id = o.value("id").toString();
                    s.playing = o.value("playing").toInt();
                    s.maxPlayers = o.value("maxPlayers").toInt();
                    s.ping = o.value("ping").toInt();
                    s.fps = o.value("fps").toDouble();
                    if (!s.id.isEmpty() && s.id.size() <= 64 && !s.id.contains(QRegularExpression("[^0-9a-fA-F-]"))) servers.push_back(s);
                }
            if (sort == 0)
                std::stable_sort(servers.begin(), servers.end(), [](const ServerInfo& a, const ServerInfo& b) {
                    return (a.ping > 0 ? a.ping : 99999) < (b.ping > 0 ? b.ping : 99999);
                });
            else if (sort == 1)
                std::stable_sort(servers.begin(), servers.end(), [](const ServerInfo& a, const ServerInfo& b) { return a.playing > b.playing; });
            else
                std::stable_sort(servers.begin(), servers.end(), [](const ServerInfo& a, const ServerInfo& b) { return a.playing < b.playing; });
            for (int i = 0; i < (int)servers.size(); i++) {
                auto* it = new QTreeWidgetItem(srvList);
                it->setText(0, QString("%1 / %2").arg(servers[i].playing).arg(servers[i].maxPlayers));
                it->setText(1, servers[i].ping > 0 ? QString("%1 ms").arg(servers[i].ping) : QString("-"));
                it->setText(2, QString::number(servers[i].fps, 'f', 0));
                it->setData(0, Qt::UserRole, i);
            }
            if (srvList->topLevelItemCount()) srvList->setCurrentItem(srvList->topLevelItem(0));
            if (code == 200 && !servers.empty())
                srvLabel->setText(QString::asprintf(TR("%d server con posti liberi", "%d servers with free places"), (int)servers.size()));
            else
                srvLabel->setText(code == 200 ? QT("Nessun server libero ora", "No free server right now")
                                              : QT("Server non disponibili", "Servers not available"));
            if (code == 429) lastPlayed->setText(QT("Roblox chiede di aspettare: riprova tra poco.", "Roblox asks to wait: try again soon."));
            else if (code != 200) lastPlayed->setText(QT("Roblox non risponde (internet?).", "Roblox does not answer (internet?)."));
        });
    }

    // ---- updates (version.txt next to the downloads on GitHub)
    void updateVersionLine() {
        if (updating) return;
        if (updBuild > SB_BUILD) {
            QString t = QString::asprintf(TR("Nuova versione: SecretBlox %s!", "New version: SecretBlox %s!"), updVersion.toUtf8().constData());
            if (!updNotes.isEmpty()) t += "\n" + updNotes;
            versionTxt->setText(t);
            updateBtn->show();
        } else {
            versionTxt->setText(QString::asprintf(TR("SecretBlox %s  ·  resta attivo in background", "SecretBlox %s  ·  stays active in the background"), VERSION));
            updateBtn->hide();
        }
    }
    void checkUpdate() {
        if (!updCheck->isChecked()) return;
        auto* r = get("https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/version.txt");
        connect(r, &QNetworkReply::finished, this, [this, r] {
            r->deleteLater();
            if (r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
            static const char* const codes[10] = {"en", "it", "en", "ro", "es", "es", "pt", "pt", "fr", "fr"};
            QString mine = QString("notes_") + codes[g_lang], en;
            updNotes.clear();
            for (const QString& line : QString::fromUtf8(r->readAll()).split('\n')) {
                QString k = line.section('=', 0, 0), v = line.section('=', 1).trimmed();
                if (k == "build") updBuild = v.toInt();
                else if (k == "version") updVersion = v;
                else if (k == mine) updNotes = v;
                else if (k == "notes_en") en = v;
            }
            if (updNotes.isEmpty()) updNotes = en;
            updateVersionLine();
        });
    }
    void startUpdate() {   // the program downloads, checks and installs the new version (install.sh)
        updating = true;
        updateBtn->setEnabled(false);
        versionTxt->setText(QString::asprintf(TR("Scarico SecretBlox %s...", "Downloading SecretBlox %s..."), updVersion.toUtf8().constData()));
        auto* p = new QProcess(this);
        connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, p](int code) {
            p->deleteLater();
            updating = false;
            updateBtn->setEnabled(true);
            if (code == 0) {
                versionTxt->setText(QT("SecretBlox aggiornato: riapri questa finestra.", "SecretBlox updated: open this window again."));
                updateBtn->hide();
            } else {
                versionTxt->setText(QT("Aggiornamento non riuscito (internet?)", "The update did not work (internet?)"));
            }
        });
        p->start(Program(), {"--update"});
    }
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    g_origStyle = QApplication::style()->name();
    g_origPalette = QApplication::palette();
    QApplication::setApplicationName("SecretBlox");
    QApplication::setDesktopFileName("secretblox");
    QFont f = QApplication::font();
    f.setFamilies({"Comic Sans MS", "Comic Neue", "Comic Relief", "Chalkboard SE", f.family()});
    QApplication::setFont(f);
    QString shot, shotChanges;
    for (int i = 1; i < argc; i++) {
        if (QString(argv[i]) == "--screenshot" && i + 1 < argc) shot = argv[++i];
        else if (QString(argv[i]) == "--screenshot-changes" && i + 1 < argc) shotChanges = argv[++i];
    }
    auto* w = new Window();
    w->resize(std::max(1000, w->sizeHint().width()), w->sizeHint().height());
    w->show();
    if (!shot.isEmpty() || !shotChanges.isEmpty())
        QTimer::singleShot(1500, w, [w, shot, shotChanges] {
            if (!shot.isEmpty()) w->grab().save(shot);
            if (!shotChanges.isEmpty()) ShowChanges(w)->grab().save(shotChanges);
            QApplication::quit();
        });
    return app.exec();
}
