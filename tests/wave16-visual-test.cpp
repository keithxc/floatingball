// Integration: add `friend class Wave16VisualTest;` to SystemPopover and
// QuickDeck. This driver intentionally exercises the production PageDisplay,
// PageTailscale, per-instance Tailscale runner and display backend injection.
// It never substitutes a preview widget, invokes a hardware setter or clicks a
// system action. Link adaptive-ui-audit.cpp and the same production sources as
// adaptive-ui-guard-test. No screenshots are produced without --screenshots.
#include "adaptive-ui-audit.h"
#include "desktopactions.h"
#include "display_brightness.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "systempopover_widgets.h"
#include "systemstatus.h"
#include "tailscale_logic.h"
#include "uilanguage.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QNetworkReply>
#include <QPainter>
#include <QPalette>
#include <QProcess>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSet>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <cmath>
#include <memory>
#include <utility>

namespace {
const QStringList allLocales{"en_US", "zh_CN", "zh_TW", "ja_JP", "ko_KR", "de_DE"};
const QList<int> allWidths{360, 520};
const QList<qreal> allScales{1., 1.5};
const QStringList allThemes{"Light", "Dark"};

struct Options {
    QString root, screenshots, output;
    QStringList locales = allLocales, themes = allThemes;
    QList<int> widths = allWidths;
    QList<qreal> scales = allScales;
    bool help = false;
};

void usage(QTextStream &out)
{
    out << "Usage: wave16-visual-test [ABS_TEST_DATA_ROOT] [options]\n"
           "  --test-data-root ABS_DIR  Existing external test root (required).\n"
           "                           Or FLOATINGBALL_TEST_DATA_ROOT.\n"
           "  --locale LOCALE          en_US|zh_CN|zh_TW|ja_JP|ko_KR|de_DE\n"
           "  --width WIDTH            360|520\n"
           "  --font-scale SCALE       1|1.5\n"
           "  --theme THEME            Light|Dark (default both)\n"
           "  --screenshots ABS_DIR    Explicit capture directory beneath root;\n"
           "                           captures en_US/zh_CN only, if selected.\n"
           "  --output ABS_FILE        Row/total summary beneath root.\n"
           "  --help                   Show this help without creating files.\n"
           "Default: 48 locale/width/font/theme rows, 4 real surfaces per row.\n"
           "Settings use an isolated temporary directory beneath the test root.\n"
           "Qt offscreen only; use QT_SCALE_FACTOR for an independent DPR run.\n";
}

bool parse(const QStringList &args, Options &options, QString &error)
{
    QSet<QString> seen;
    if (args.size() == 2 && args[1] == "--help") { options.help = true; return true; }
    for (int i = 1; i < args.size(); ++i) {
        const QString key = args[i];
        if (!key.startsWith('-')) {
            if (!options.root.isEmpty()) { error = "duplicate test-data root"; return false; }
            options.root = key;
            continue;
        }
        if (seen.contains(key) || i + 1 == args.size()) {
            error = "duplicate option or missing value: " + key; return false;
        }
        seen.insert(key);
        const QString value = args[++i];
        bool ok = false;
        if (key == "--test-data-root") {
            if (!options.root.isEmpty()) { error = "duplicate test-data root"; return false; }
            options.root = value;
        } else if (key == "--locale" && allLocales.contains(value)) options.locales = {value};
        else if (key == "--theme" && allThemes.contains(value)) options.themes = {value};
        else if (key == "--width") {
            const int width = value.toInt(&ok);
            if (!ok || !allWidths.contains(width)) { error = "invalid width: " + value; return false; }
            options.widths = {width};
        } else if (key == "--font-scale") {
            const qreal scale = value.toDouble(&ok);
            if (!ok || !std::isfinite(scale) || !allScales.contains(scale)) {
                error = "invalid font scale: " + value; return false;
            }
            options.scales = {scale};
        } else if (key == "--screenshots") options.screenshots = value;
        else if (key == "--output") options.output = value;
        else { error = "unknown option or unsupported value: " + key + " " + value; return false; }
        if (value.isEmpty()) { error = "empty option value: " + key; return false; }
    }
    if (options.root.isEmpty()) options.root = qEnvironmentVariable("FLOATINGBALL_TEST_DATA_ROOT");
    if (options.root.isEmpty()) { error = "explicit external test-data root required"; return false; }
    return true;
}

bool inside(const QString &path, const QString &directory)
{
    return path == directory || path.startsWith(directory + '/');
}

// Canonicalize the longest existing ancestor BEFORE any mkdir/open. Reject
// dangling symlinks and non-directory ancestors, including a symlink into source.
QString prospectiveCanonical(const QString &input)
{
    if (input.isEmpty() || !QDir::isAbsolutePath(input)) return {};
    QString candidate = QDir::cleanPath(input);
    QStringList missing;
    while (!QFileInfo::exists(candidate)) {
        if (QFileInfo(candidate).isSymLink()) return {};
        const QFileInfo info(candidate);
        missing.prepend(info.fileName());
        const QString parent = info.absolutePath();
        if (parent == candidate) return {};
        candidate = parent;
    }
    QFileInfo ancestor(candidate);
    if (!missing.isEmpty() && !ancestor.isDir()) return {};
    candidate = ancestor.canonicalFilePath();
    if (candidate.isEmpty()) return {};
    for (const auto &component : missing) candidate = QDir(candidate).filePath(component);
    return QDir::cleanPath(candidate);
}

QString sourceRoot()
{
#ifdef FLOATINGBALL_SOURCE_DIR
    return QFileInfo(QStringLiteral(FLOATINGBALL_SOURCE_DIR)).canonicalFilePath();
#else
    // CMake normally provides an absolute source filename. If another compiler
    // uses a relative __FILE__, fail closed unless the current source exists.
    const QFileInfo source(QString::fromUtf8(__FILE__));
    if (!source.exists()) return {};
    QDir directory(source.canonicalPath());
    if (!directory.cdUp() || !QFileInfo(directory.filePath("systempopover.h")).isFile()) return {};
    return directory.canonicalPath();
#endif
}

bool validatePaths(Options &options, QString &error)
{
    const QString source = sourceRoot();
    const QFileInfo rootInfo(options.root);
    const QString root = rootInfo.canonicalFilePath();
    if (source.isEmpty() || !QDir::isAbsolutePath(options.root) || root.isEmpty() ||
        !rootInfo.isDir() || !rootInfo.isWritable() || root == "/" ||
        inside(root, source) || inside(source, root)) {
        error = "test-data root must be an existing writable external directory, separate from source";
        return false;
    }
    options.root = root;
    for (QString *path : {&options.screenshots, &options.output}) {
        if (path->isEmpty()) continue;
        const QString resolved = prospectiveCanonical(*path);
        if (resolved.isEmpty() || resolved == root || !inside(resolved, root) || inside(resolved, source)) {
            error = "output must be an absolute path beneath the external test-data root: " + *path;
            return false;
        }
        *path = resolved;
    }
    if ((!options.screenshots.isEmpty() && QFileInfo::exists(options.screenshots) &&
         !QFileInfo(options.screenshots).isDir()) ||
        (!options.output.isEmpty() && QFileInfo::exists(options.output))) {
        error = "capture target must be a directory; summary must name a new file"; return false;
    }
    if (!options.output.isEmpty() && !options.screenshots.isEmpty() &&
        inside(options.screenshots, options.output)) {
        error = "summary file cannot be an ancestor of the screenshot directory"; return false;
    }
    return true;
}

QString plain(QString value)
{
    if (!Qt::mightBeRichText(value)) return value;
    QTextDocument document; document.setHtml(value); return document.toPlainText();
}

QString ownText(QWidget *widget)
{
    QStringList parts{widget->accessibleName(), widget->accessibleDescription(), plain(widget->toolTip())};
    if (auto *label = qobject_cast<QLabel *>(widget)) parts << plain(label->text());
    if (auto *button = qobject_cast<QAbstractButton *>(widget)) parts << plain(button->text());
    if (auto *accessible = QAccessible::queryAccessibleInterface(widget))
        parts << accessible->text(QAccessible::Name) << accessible->text(QAccessible::Description);
    return parts.join('\n');
}

QString visibleText(QWidget *root)
{
    QString text = ownText(root);
    for (auto *child : root->findChildren<QWidget *>())
        if (child->isVisibleTo(root)) text += '\n' + ownText(child);
    return text;
}

QList<DisplayBrightnessInfo> displays()
{
    return {
        {"fixture-built-in", QStringLiteral("Built-in Liquid Retina XDR · 工作室主显示器 / Hauptbildschirm"),
         true, true, 64, true, "fixture-native"},
        {"fixture-external", QStringLiteral("Studio Display Pro UltraWide · 外接创作屏幕 / Creative workspace"),
         false, false, 37, true, "fixture-ddc"},
        {"fixture-read-only", QStringLiteral("Projector Presentation Display · 会议室投影 / Nicht steuerbar"),
         false, false, 0, false, "fixture-unsupported"}
    };
}

class FixtureBrightness final : public DisplayBrightnessBackend {
public:
    int queries = 0, callbacks = 0;
    QList<QPair<QString, int>> writes;
    void query(std::function<void(QList<DisplayBrightnessInfo>)> callback) override
    {
        ++queries;
        QTimer::singleShot(0, qApp, [this, callback = std::move(callback)] {
            ++callbacks;
            callback(displays());
        });
    }
    void set(const QString &id, int percent) override { writes.append({id, percent}); }
};

// Every service read goes through this real CLI-result seam, including the
// independent debug-prefs read. Unexpected commands fail without executing them.
struct FixtureTailscale {
    QList<QStringList> calls;
    static QByteArray status()
    {
        return R"JSON({
          "BackendState":"Running","MagicDNSSuffix":"wave16.ts.net",
          "CurrentTailnet":{"Name":"Shared Studio / 国际团队 · Entwicklungsnetzwerk"},
          "Self":{"ID":"self","HostName":"FloatingBall Studio Mac","Online":true,
                  "DNSName":"floatingball.wave16.ts.net.","TailscaleIPs":["100.64.0.10"]},
          "ExitNodeStatus":{"ID":"exit-office","Online":true,"TailscaleIPs":["100.64.0.20"]},
          "Peer":{
            "office-key":{"ID":"exit-office","HostName":"Office Gateway International Long Name",
              "DNSName":"office-gateway.wave16.ts.net.","TailscaleIPs":["100.64.0.20"],
              "OS":"linux","ExitNodeOption":true,"ExitNode":true,"Online":true,"Active":true},
            "mullvad-key":{"ID":"exit-mullvad","HostName":"Mullvad Stockholm Creative Studio Gateway",
              "DNSName":"se-sto-wg-001.mullvad.ts.net.","TailscaleIPs":["100.64.0.30"],
              "OS":"linux","ExitNodeOption":true,"Online":true,
              "Tags":["tag:mullvad-exit-node"],
              "Location":{"Country":"Sweden","CountryCode":"SE","City":"Stockholm","CityCode":"sto"}},
            "offline-key":{"ID":"exit-offline","HostName":"Offline Travel Gateway Long Identity",
              "DNSName":"travel-gateway.wave16.ts.net.","TailscaleIPs":["100.64.0.40"],
              "OS":"linux","ExitNodeOption":true,"Online":false,"Active":false}
          }
        })JSON";
    }
    void run(const QStringList &args, Tailscale::Completion done)
    {
        calls.append(args);
        if (args == QStringList{"status", "--json"}) done({0, status(), {}});
        else if (args == QStringList{"debug", "prefs"})
            done({0, QByteArray(R"({"ExitNodeAllowLANAccess":true})"), {}});
        else done({1, {}, QByteArray("Wave16 refused a non-fixture command")});
    }
};

void applyTheme(const QString &theme, const QPalette &base)
{
    const bool dark = theme == "Dark";
    QApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    QPalette palette(base);
    palette.setColor(QPalette::Window, QColor(dark ? "#1c2029" : "#f4f6fb"));
    palette.setColor(QPalette::WindowText, QColor(dark ? "#f4f6fb" : "#202632"));
    palette.setColor(QPalette::Base, QColor(dark ? "#242a36" : "#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor(dark ? "#303746" : "#e9edf4"));
    palette.setColor(QPalette::Text, palette.color(QPalette::WindowText));
    palette.setColor(QPalette::Button, palette.color(QPalette::Base));
    palette.setColor(QPalette::ButtonText, palette.color(QPalette::WindowText));
    QApplication::setPalette(palette);
}
} // namespace

class Wave16VisualTest {
    // This is an independent audit instance; counts never include Wave12's run.
    AdaptiveGuard::Audit audit;
    const Options options;
    FixtureBrightness &brightness;
    QTextStream &summary;
    QString locale, theme;
    int width = 360, captures = 0, tailscaleStatusReads = 0, tailscalePrefsReads = 0;
    qreal scale = 1.;

    void noBackends(QWidget *root)
    {
        audit.require(root->findChildren<QProcess *>().isEmpty(), "no external process children");
        audit.require(root->findChildren<QNetworkReply *>().isEmpty(), "no backend network requests");
        audit.require(brightness.writes.isEmpty(), "fixture backend received no hardware writes");
        for (const auto *timer : root->findChildren<QTimer *>())
            if (timer->isSingleShot() && timer->interval() == 75)
                audit.require(!timer->isActive(), "no production hardware debounce was scheduled");
    }

    void verifyDisplays(QWidget *root)
    {
        const auto cards = root->findChildren<QWidget *>("displayBrightnessCard");
        audit.require(cards.size() == 3, "three real production display cards");
        for (const auto &display : displays()) {
            QList<QWidget *> matching;
            for (auto *card : cards)
                if (card->property("displayId").toString() == display.id) matching << card;
            audit.require(matching.size() == 1, "one production card per stable display id: " + display.id);
            if (matching.size() != 1) continue;
            auto *card = matching.first();
            audit.require(card->isVisibleTo(root) && ownText(card).contains(display.name),
                          "visible display card retains full identity: " + display.name);
            if (!display.controllable)
                audit.require(visibleText(card).contains(UiLanguage::text("此显示器暂不支持亮度调节")),
                              "unsupported card explains its capability in the current locale");
        }
        QHash<QString, int> enabled;
        for (auto *widget : root->findChildren<QWidget *>()) {
            if (!widget->isVisibleTo(root)) continue;
            auto *slider = qobject_cast<QSlider *>(widget);
            auto *capsule = dynamic_cast<CapsuleSlider *>(widget);
            if (!slider && !capsule) continue;
            const QString id = widget->property("displayId").toString();
            if (id.isEmpty()) continue; // The volume control is not a display.
            const auto fixture = displays();
            for (const auto &display : fixture) {
                if (display.id != id) continue;
                if (widget->isEnabled()) ++enabled[id];
                audit.require(widget->isEnabled() == display.controllable,
                              "display slider enabled state: " + id);
                if (display.controllable)
                    audit.require((slider ? slider->value() : capsule->value()) == display.percent,
                                  "async display brightness reached real slider: " + id);
            }
        }
        for (const auto &display : displays())
            audit.require(enabled.value(display.id) == (display.controllable ? 1 : 0),
                          "one enabled slider per controllable display, none for unsupported: " + display.id);
    }

    void capture(QWidget *root, const QString &surface)
    {
        if (options.screenshots.isEmpty() || (locale != "en_US" && locale != "zh_CN")) return;
        // Grab at native DPR and composite with SourceOver. UI alpha, rounded
        // corners and fractional-DPR glyph rasterization remain untouched.
        const QImage raw = root->grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const qreal dpr = raw.devicePixelRatio();
        audit.require(!raw.isNull() && std::abs(dpr - root->devicePixelRatioF()) < .01,
                      "capture preserves native DPR");
        if (raw.isNull()) return;
        bool translucent = false;
        for (int y = 0; y < raw.height() && !translucent; ++y)
            for (int x = 0; x < raw.width(); ++x) {
                const int alpha = qAlpha(raw.pixel(x, y));
                if (alpha > 0 && alpha < 255) { translucent = true; break; }
            }
        audit.require(translucent, "real translucent panel paint retained in capture");
        QImage composite(raw.size(), QImage::Format_RGB32);
        composite.setDevicePixelRatio(dpr);
        composite.fill(QApplication::palette().color(QPalette::Window));
        QPainter painter(&composite);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.drawImage(QPointF(0, 0), raw);
        painter.end();
        if (qAlpha(raw.pixel(0, 0)) == 0)
            audit.require(composite.pixelColor(0, 0) == QApplication::palette().color(QPalette::Window),
                          "transparent corner composites onto the selected theme background");
        audit.require(composite.size() == raw.size() && composite.devicePixelRatio() == dpr,
                      "compositing never resizes or resamples the native capture");
        const QString filename = QStringLiteral("%1-%2-%3-width%4-font%5-dpr%6.png")
            .arg(locale, theme, surface).arg(width).arg(scale, 0, 'g', 3).arg(dpr, 0, 'g', 3);
        const QString target = QDir(options.screenshots).filePath(filename);
        audit.require(!QFileInfo::exists(target), "capture target must be new: " + filename);
        if (QFileInfo::exists(target)) return;
        audit.require(composite.save(target, "PNG"), "saved composited capture: " + filename);
        if (QFileInfo::exists(target)) ++captures;
    }

    void inspect(QWidget *root, const QString &surface)
    {
        // Keep a constrained production-style viewport during the actual audit;
        // the large-font/narrow rows must prove genuine scroll reachability.
        root->resize(width, 600);
        root->show();
        AdaptiveGuard::settle();
        root->resize(width, 600);
        AdaptiveGuard::settle();
        const int beforeScroll = audit.scrollChecks, beforeKeyboard = audit.keyboardVisits;
        audit.panel(root, width, surface); // Includes scroll-aware clipping and safe Tab/Backtab.
        audit.require(root->height() == 600, "constrained audit viewport stays exactly 600 logical pixels high");
        audit.require(audit.scrollChecks > beforeScroll && audit.keyboardVisits > beforeKeyboard,
                      "each real surface received scroll-aware and keyboard checks: " + surface);
        // The keyboard audit can scroll the page while traversing offscreen
        // controls. Return to the top for reproducible screenshots.
        for (auto *area : root->findChildren<QScrollArea *>())
            if (area->isVisibleTo(root)) area->verticalScrollBar()->setValue(0);
        AdaptiveGuard::settle();
        capture(root, surface + "-viewport");
        noBackends(root);
        if (options.screenshots.isEmpty() || (locale != "en_US" && locale != "zh_CN")) return;
        int overflow = 0;
        for (auto *area : root->findChildren<QScrollArea *>())
            if (area->isVisibleTo(root)) overflow = qMax(overflow, area->verticalScrollBar()->maximum());
        if (!overflow) return;
        // Extra capture evidence includes all three cards when the audited
        // viewport scrolls. Only the window grows: leave real scroll widgets,
        // font metrics, height-for-width calculations and policies untouched.
        for (int attempt = 0; attempt < 4 && overflow; ++attempt) {
            root->resize(width, qMin(4800, root->height() + overflow + 8));
            AdaptiveGuard::settle();
            overflow = 0;
            for (auto *area : root->findChildren<QScrollArea *>()) {
                if (!area->isVisibleTo(root)) continue;
                area->verticalScrollBar()->setValue(0);
                overflow = qMax(overflow, area->verticalScrollBar()->maximum());
            }
        }
        audit.require(overflow == 0, "full capture includes the complete production scroll contents: " + surface);
        capture(root, surface + "-full");
    }

    void verifyTailscale(QWidget *page)
    {
        const QString text = visibleText(page);
        for (const auto &identity : {QStringLiteral("Office Gateway International Long Name"),
                                    QStringLiteral("Mullvad Stockholm Creative Studio Gateway"),
                                    QStringLiteral("Offline Travel Gateway Long Identity")})
            audit.require(text.contains(identity), "visible Tailscale node identity: " + identity);
        bool location = false, selected = false, offline = false;
        auto *direct = page->findChild<QAbstractButton *>("tailscaleDirect");
        auto *lanWidget = page->findChild<QWidget *>("tailscaleAllowLan");
        const auto *lan = dynamic_cast<IosToggleSwitch *>(lanWidget);
        const auto nodes = page->findChildren<QAbstractButton *>("tailscaleExitNode");
        audit.require(nodes.size() == 3, "regular, Mullvad and offline production exit rows");
        QList<QWidget *> widgets{page}; widgets.append(page->findChildren<QWidget *>());
        for (auto *widget : widgets) {
            if (!widget->isVisibleTo(page)) continue;
            const QString label = ownText(widget);
            location |= label.contains("Sweden") && label.contains("Stockholm") && label.contains(QChar(0xb7));
            if (auto *button = qobject_cast<QAbstractButton *>(widget);
                button && button->objectName() == "tailscaleExitNode") {
                const QString row = visibleText(button);
                selected |= row.contains("Office Gateway International Long Name") && button->isEnabled() &&
                            button->property("connected").toBool() && row.contains(QChar(0x2713));
                offline |= row.contains("Offline Travel Gateway Long Identity") && !button->isEnabled() &&
                           !button->property("tailscaleOnline").toBool() &&
                           row.contains(UiLanguage::text("离线，仅供查看"));
            }
        }
        audit.require(location, "visible Mullvad location preserves country · city");
        audit.require(selected, "active exit node has real connected styling and visible checkmark");
        audit.require(offline, "offline exit node remains visible and disabled");
        audit.require(direct && direct->isVisibleTo(page) && direct->isEnabled() &&
                      visibleText(direct).contains(UiLanguage::text("直连")) &&
                      !direct->property("connected").toBool(), "real Direct choice is available and unselected");
        audit.require(lan && lan->isVisibleTo(page) && lan->isEnabled() && lan->isChecked() &&
                      ownText(lanWidget).contains(UiLanguage::text("允许访问局域网")),
                      "real LAN option reflects asynchronous prefs fixture");
    }

    void system()
    {
        SystemStatusMonitor monitor;
        SystemStatusSnapshot snapshot;
        snapshot.volumeAvailable = true; snapshot.volumePercent = 73;
        snapshot.brightnessAvailable = true; snapshot.brightnessPercent = 64;
        snapshot.networkConnected = true; snapshot.networkText = AdaptiveGuard::sample(locale);
        snapshot.signalQuality = 92;
        snapshot.batteryPresent = true; snapshot.batteryPercent = 89;
        snapshot.bluetoothAvailable = true; snapshot.bluetoothPowered = true;
        snapshot.powerProfile = "balanced";
        monitor.setSnapshotForTest(snapshot);
        FixtureTailscale tailscale;
        SystemPopover pop(&monitor);
        pop.setAutoDismissEnabled(false);
        pop.setTailscaleRunnerForTest([&tailscale](const QStringList &args, Tailscale::Completion done) {
            tailscale.run(args, std::move(done));
        });
        pop.setMprisPreviewForTest(AdaptiveGuard::sample(locale), "FloatingBall Visual Fixture", true);
        pop.applyAudioVisuals(73, false, true);
        pop.syncHomeFromSnapshot();
        pop.m_netStatsTimer->stop();
        pop.m_netStatusRefreshDebounce->stop();
        const int beforeQueries = brightness.queries, beforeCallbacks = brightness.callbacks;
        pop.syncBrightness();
        AdaptiveGuard::settle();
        audit.require(brightness.queries > beforeQueries && brightness.callbacks > beforeCallbacks,
                      "SystemPopover syncBrightness exercises asynchronous fake backend offscreen");
        for (const auto page : {SystemPopover::PageHome, SystemPopover::PageTailscale, SystemPopover::PageDisplay}) {
            pop.showPage(page);
            pop.m_netStatsTimer->stop();
            pop.m_netStatusRefreshDebounce->stop();
            AdaptiveGuard::settle();
            const QString name = page == SystemPopover::PageHome ? "SystemPopover-Home" :
                page == SystemPopover::PageTailscale ? "SystemPopover-Tailscale" : "SystemPopover-Display";
            audit.require(pop.currentPage() == page && pop.m_stack->currentWidget() &&
                          pop.m_stack->currentIndex() == static_cast<int>(page), "actual production page selected");
            inspect(&pop, name);
            auto *activePage = pop.m_stack->currentWidget();
            if (!activePage) continue;
            if (page == SystemPopover::PageDisplay) verifyDisplays(activePage);
            if (page == SystemPopover::PageTailscale) verifyTailscale(activePage);
            if (page != SystemPopover::PageHome)
                audit.require(pop.m_titleLbl->text() == (page == SystemPopover::PageDisplay
                              ? UiLanguage::text("多显示器亮度") : QStringLiteral("Tailscale")),
                              "actual localized page heading");
            else {
                audit.require(pop.m_brightnessSlider->isVisibleTo(&pop) &&
                              pop.m_brightnessSlider->value() == 64 &&
                              pop.m_brightnessSlider->property("displayId").toString() == "fixture-built-in",
                              "Home exposes the async primary display brightness");
                audit.require(visibleText(activePage).contains("Office Gateway International Long Name"),
                              "Home Tailscale entry shows the active exit identity");
            }
            audit.require(!pop.m_volumeDebounce->isActive() && !pop.hasPendingBrightnessWrites(),
                          "painting/focus traversal schedules no audio or per-display hardware setter");
        }
        bool status = false, prefs = false;
        for (const auto &args : tailscale.calls) {
            status |= args == QStringList{"status", "--json"};
            prefs |= args == QStringList{"debug", "prefs"};
            if (args == QStringList{"status", "--json"}) ++tailscaleStatusReads;
            if (args == QStringList{"debug", "prefs"}) ++tailscalePrefsReads;
            audit.require(args == QStringList{"status", "--json"} || args == QStringList{"debug", "prefs"},
                          "Tailscale fixture received only status/debug prefs reads: " + args.join(' '));
        }
        audit.require(status && prefs, "real service exercised status and debug prefs runner");
        pop.hide();
    }

    void quickDeck()
    {
        QuickDeck deck;
        deck.acceptVolume(deck.m_volumeRevision, 73, false, true);
        const int beforeQueries = brightness.queries, beforeCallbacks = brightness.callbacks;
        deck.syncBrightness();
        AdaptiveGuard::settle();
        audit.require(brightness.queries > beforeQueries && brightness.callbacks > beforeCallbacks,
                      "QuickDeck syncBrightness exercises asynchronous fake backend offscreen");
        deck.show(); AdaptiveGuard::settle();
        auto *selector = deck.findChild<QComboBox *>("deckDisplaySelector");
        auto *slider = deck.findChild<QSlider *>("deckBrightnessSlider");
        auto *status = deck.findChild<QLabel *>("deckDisplayStatus");
        audit.require(selector && selector->isVisibleTo(&deck) && selector->count() == 3 &&
                      slider && status, "QuickDeck real monitor selector exposes all three displays");
        if (status) {
            const QFontMetricsF actual(status->font()), requested(QApplication::font());
            audit.require(std::abs(actual.height() - requested.height()) < .5,
                          "scaled application font reaches the real QuickDeck display status");
        }
        if (selector && slider && status) {
            const int originalIndex = selector->currentIndex();
            audit.require(selector->currentData().toString() == "fixture-built-in" && slider->value() == 64,
                          "QuickDeck initially selects the primary display");
            for (const auto &display : displays()) {
                const int index = selector->findData(display.id);
                audit.require(index >= 0, "QuickDeck selector retains stable display id: " + display.id);
                if (index < 0) continue;
                audit.require(selector->itemData(index, Qt::AccessibleTextRole).toString().contains(display.name) &&
                              selector->itemData(index, Qt::ToolTipRole).toString().contains(display.name),
                              "QuickDeck selector retains full monitor identity: " + display.id);
                // Selection retargets the view with signal-blocked slider values.
                // It is safe and must never enqueue a hardware write.
                selector->setCurrentIndex(index); AdaptiveGuard::settle();
                audit.require(slider->isEnabled() == display.controllable &&
                              selector->currentData().toString() == display.id &&
                              ownText(selector).contains(display.name) &&
                              slider->accessibleName().contains(display.name),
                              "selected monitor identity/capability: " + display.id);
                if (display.controllable)
                    audit.require(slider->value() == display.percent, "selected monitor brightness: " + display.id);
                else audit.require(status->text() == UiLanguage::text("此显示器不支持亮度调节"),
                                   "unsupported QuickDeck selection explains disabled slider");
                noBackends(&deck);
            }
            selector->setCurrentIndex(originalIndex); AdaptiveGuard::settle();
        }
        inspect(&deck, "QuickDeck");
        const auto *title = deck.findChild<QLabel *>("deckTitle");
        audit.require(title && title->isVisibleTo(&deck) && title->text() == UiLanguage::text("触控快捷甲板"),
                      "QuickDeck actual localized title");
        audit.require(!deck.m_volumeDebounce->isActive() && !deck.m_brightnessDebounce->isActive(),
                      "QuickDeck focus/paint schedules no legacy audio or brightness setter");
        for (auto *timer : deck.m_displayDebounces)
            audit.require(!timer->isActive(), "QuickDeck selection/focus schedules no per-display write");
        deck.hide();
    }

public:
    Wave16VisualTest(Options options, FixtureBrightness &fixture, QTextStream &output)
        : options(std::move(options)), brightness(fixture), summary(output) {}

    int run()
    {
        const QFont font = QApplication::font();
        const QPalette palette = QApplication::palette();
        const auto scheme = QApplication::styleHints()->colorScheme();
        const QLocale originalLocale;
        int rows = 0;
        for (const auto &language : options.locales) for (const int requestedWidth : options.widths)
            for (const qreal fontScale : options.scales) for (const auto &requestedTheme : options.themes) {
                locale = language; width = requestedWidth; scale = fontScale; theme = requestedTheme;
                QFont scaled(font);
                if (font.pointSizeF() > 0) scaled.setPointSizeF(font.pointSizeF() * scale);
                else scaled.setPixelSize(qMax(1, qRound(font.pixelSize() * scale)));
                QApplication::setFont(scaled);
                applyTheme(theme, palette);
                audit.context = QStringLiteral("Wave16/locale=%1/theme=%2/width=%3/font=%4/dpr=%5")
                    .arg(locale, theme).arg(width).arg(scale).arg(qApp->devicePixelRatio());
                const int failures = audit.failures, panels = audit.panels, texts = audit.texts;
                const int keyboard = audit.keyboardVisits, accessible = audit.accessibleControls;
                audit.require(UiLanguage::install(QLocale(locale)), "real application translation catalog installed");
                if (locale != "zh_CN")
                    audit.require(UiLanguage::text("多显示器亮度") != QStringLiteral("多显示器亮度") &&
                                  UiLanguage::text("直连") != QStringLiteral("直连"),
                                  "new production captions use a translated catalog");
                system(); quickDeck();
                audit.require(audit.panels - panels == 4, "exactly four real Wave16 surfaces audited per row");
                audit.require(audit.texts > texts && audit.keyboardVisits > keyboard &&
                              audit.accessibleControls > accessible, "real text/accessibility/keyboard audit ran");
                audit.require(brightness.writes.isEmpty(), "zero injected hardware writes after complete row");
                summary << "WAVE16 ROW " << audit.context << " panels=" << audit.panels - panels
                        << " text=" << audit.texts - texts << " failures=" << audit.failures - failures << '\n';
                summary.flush(); ++rows;
            }
        summary << "WAVE16 TOTAL rows=" << rows << " panels=" << audit.panels
                << " checks=" << audit.checks << " text=" << audit.texts << " lines=" << audit.lines
                << " ancestor-clips=" << audit.clipChecks << " sibling-pairs=" << audit.siblingPairs
                << " scroll-reachability=" << audit.scrollChecks << " paints=" << audit.paints
                << " accessible-controls=" << audit.accessibleControls << " keyboard-visits=" << audit.keyboardVisits
                << " brightness-queries=" << brightness.queries << " brightness-callbacks=" << brightness.callbacks
                << " tailscale-status-reads=" << tailscaleStatusReads << " tailscale-prefs-reads=" << tailscalePrefsReads
                << " hardware-writes=" << brightness.writes.size() << " captures=" << captures
                << " failures=" << audit.failures << '\n';
        summary.flush();
        QApplication::setFont(font); QApplication::setPalette(palette);
        QApplication::styleHints()->setColorScheme(scheme);
        UiLanguage::install(originalLocale);
        return audit.failures ? 1 : 0;
    }
};

int main(int argc, char **argv)
{
    QStringList args;
    for (int i = 0; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    Options options; QString error;
    QTextStream diagnostic(stderr);
    if (!parse(args, options, error)) { diagnostic << error << '\n'; usage(diagnostic); return 2; }
    if (options.help) { QTextStream out(stdout); usage(out); return 0; }
    if (!validatePaths(options, error)) { diagnostic << error << '\n'; return 2; }
    bool dprOk = true;
    const qreal dpr = qEnvironmentVariable("QT_SCALE_FACTOR", "1").toDouble(&dprOk);
    if (!dprOk || !std::isfinite(dpr) || dpr <= 0 || dpr > 4) {
        diagnostic << "QT_SCALE_FACTOR must be finite and in (0,4]\n"; return 2;
    }
    QTemporaryDir scratch(QDir(options.root).filePath("wave16-settings-XXXXXX"));
    if (!scratch.isValid()) { diagnostic << "cannot isolate settings beneath test-data root\n"; return 2; }
    // All paths above were checked without creating a directory or opening a
    // file. This is the first output creation, after validation is complete.
    if ((!options.screenshots.isEmpty() && !QDir().mkpath(options.screenshots)) ||
        (!options.output.isEmpty() && !QDir().mkpath(QFileInfo(options.output).absolutePath()))) return 2;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("XDG_CONFIG_HOME", scratch.path().toUtf8());
    qputenv("XDG_CACHE_HOME", scratch.path().toUtf8());
    qputenv("XDG_DATA_HOME", scratch.path().toUtf8());
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, scratch.path());
    int qtArgc = 1; // Our validated options cannot override Qt's offscreen mode.
    QApplication app(qtArgc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName("FloatingBall"); app.setApplicationName("FloatingBall");
    app.setStyle("Fusion");
    QFont normal = app.font(); normal.setPointSizeF(13.); normal.setWeight(QFont::Normal);
    normal.setItalic(false); app.setFont(normal);
    {
        QSettings settings;
        settings.setFallbacksEnabled(false);
        settings.setValue("dock/initialized", true);
        settings.setValue("clipboard/enabled", false);
        settings.setValue("ball/multiScreenEnabled", false);
        settings.setValue("appearance/panelTintOpacity", .58);
        settings.setValue("appearance/panelBlurEnabled", true);
        settings.sync();
        if (settings.status() != QSettings::NoError ||
            !inside(QFileInfo(settings.fileName()).canonicalFilePath(), scratch.path())) return 2;
    }
    std::unique_ptr<QFile> output;
    if (!options.output.isEmpty()) {
        output = std::make_unique<QFile>(options.output);
        if (!output->open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Text)) return 2;
    }
    QTextStream summary(stdout);
    if (output) summary.setDevice(output.get());
    FixtureBrightness brightness;
    DesktopActions::setDisplayBrightnessBackendForTesting(&brightness);
    Wave16VisualTest test(options, brightness, summary);
    const int result = test.run();
    // Invalidate outstanding callbacks while the nonowning fixture still lives.
    DesktopActions::setDisplayBrightnessBackendForTesting(nullptr);
    return result;
}
