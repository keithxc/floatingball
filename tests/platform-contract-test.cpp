// Cross-platform architecture contract test executed identically on macOS, Linux, and Windows.
// Guards shared AppCatalogBackend/AppDockModel, PlatformCapabilities, UiKit primitives,
// 4-edge AppLauncherPopover + AlphabetWaveRail behavior, and TailscalePage geometry.
#include "appcatalog_backend.h"
#include "appdock.h"
#include "applauncher.h"
#include "applauncher_wave.h"
#include "floatingball.h"
#include "panelbackdrop.h"
#include "platform_capabilities.h"
#include "systempopover.h"
#include "systemstatus.h"
#include "tailscale_logic.h"
#include "uikit_widgets.h"
#include "uilanguage.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <QToolButton>

#include <cstdio>
#include <functional>
#include <stdexcept>

namespace {

void check(bool cond, const char *msg)
{
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        throw std::runtime_error(msg);
    }
    std::printf("PASS: %s\n", msg);
}

void pump(int ms = 30)
{
    QElapsedTimer t;
    t.start();
    do {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    } while (t.elapsed() < ms);
}

bool eventually(const std::function<bool()> &pred, int timeoutMs = 1500)
{
    QElapsedTimer t;
    t.start();
    do {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        if (pred()) return true;
    } while (t.elapsed() < timeoutMs);
    return false;
}

void clickWidget(QWidget *w)
{
    const QPointF pt(w->rect().center());
    const QPointF global(w->mapToGlobal(pt.toPoint()));
    QMouseEvent press(QEvent::MouseButtonPress, pt, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, pt, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(w, &press);
    QCoreApplication::sendEvent(w, &release);
}

void writeDesktopFile(const QString &path, const QString &name, const QString &execCmd,
                      const QString &keywords, const QString &categories)
{
    QFile f(path);
    check(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text),
          "write synthetic desktop fixture");
    QTextStream out(&f);
    out << "[Desktop Entry]\n"
        << "Type=Application\n"
        << "Name=" << name << "\n"
        << "Exec=" << execCmd << "\n"
        << "Keywords=" << keywords << "\n"
        << "Categories=" << categories << "\n";
}

QByteArray fakeTailscaleStatusJson()
{
    auto makePeer = [](const QString &id, const QString &host, const QString &ip,
                       bool online, bool exitOpt) {
        return QJsonObject{
            {"ID", id},
            {"HostName", host},
            {"DNSName", host.toLower() + QStringLiteral(".example.ts.net.")},
            {"OS", QStringLiteral("linux")},
            {"TailscaleIPs", QJsonArray{ip}},
            {"Online", online},
            {"Active", online},
            {"CurAddr", online ? QStringLiteral("192.168.10.20:41641") : QString()},
            {"Relay", QStringLiteral("tok")},
            {"RxBytes", online ? 4096 : 0},
            {"TxBytes", online ? 8192 : 0},
            {"ExitNodeOption", exitOpt},
            {"ExitNode", false},
            {"Location", QJsonObject{{"CountryCode", "JP"}, {"City", "Tokyo"}}}
        };
    };
    QJsonObject root{
        {"BackendState", QStringLiteral("Running")},
        {"Self", QJsonObject{
            {"HostName", QStringLiteral("contract-host")},
            {"TailscaleIPs", QJsonArray{QStringLiteral("100.64.0.1")}},
            {"Online", true},
            {"Relay", QStringLiteral("tok")}
        }},
        {"CurrentTailnet", QJsonObject{
            {"Name", QStringLiteral("contract.ts.net")},
            {"MagicDNSSuffix", QStringLiteral("contract.ts.net")}
        }},
        {"Peer", QJsonObject{
            {"peer-exit", makePeer(QStringLiteral("id-exit"), QStringLiteral("ExitTokyo"),
                                   QStringLiteral("100.64.0.2"), true, true)},
            {"peer-work", makePeer(QStringLiteral("id-work"), QStringLiteral("WorkNode"),
                                   QStringLiteral("100.64.0.3"), true, false)}
        }}
    };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

void verifyPlatformCapabilitiesAndUiKit()
{
    check(!PlatformCapabilities::emptySearchFooterHint().trimmed().isEmpty(),
          "PlatformCapabilities::emptySearchFooterHint is non-empty");
    check(!PlatformCapabilities::hotspotRowTitle().trimmed().isEmpty(),
          "PlatformCapabilities::hotspotRowTitle is non-empty");
    check(!PlatformCapabilities::hotspotRowTooltip().trimmed().isEmpty(),
          "PlatformCapabilities::hotspotRowTooltip is non-empty");
    check(!PlatformCapabilities::hotspotIdleSubtitle(QStringLiteral("ContractNet")).trimmed().isEmpty(),
          "PlatformCapabilities::hotspotIdleSubtitle is non-empty");

    const QFont mono = UiKit::DesignTokens::monospaceFont(QFont::Bold, 12);
    check(mono.weight() >= QFont::Bold && mono.pixelSize() == 12 && !mono.family().isEmpty(),
          "UiKit::DesignTokens::monospaceFont resolves concrete system fixed font");

    UiKit::CrispCheckBox cb(QStringLiteral("Auto Capture"));
    cb.setStyleSheet(QStringLiteral(
        "QCheckBox::indicator { width:16px; height:16px; border-radius:4px; "
        "border:1px solid #64748b; background:rgba(255,255,255,10); }"
        "QCheckBox::indicator:checked { background:#3b82f6; border-color:#93c5fd; }"));
    cb.resize(160, 28);
    cb.setChecked(false);
    const QImage uncheckedImg = cb.grab().toImage();
    cb.setChecked(true);
    const QImage checkedImg = cb.grab().toImage();
    check(!uncheckedImg.isNull() && !checkedImg.isNull() && uncheckedImg != checkedImg,
          "UiKit::CrispCheckBox paints distinct checked/unchecked vector indicator");

    QWidget probe;
    probe.resize(120, 120);
    PanelBackdrop::setTransientTransform(&probe, QPointF(12.0, 0.0), 1.0, QPointF(), 0.75);
    PanelBackdrop::setTransientTransform(&probe, QPointF(), 1.0, QPointF(), 1.0);
    check(true, "PanelBackdrop::setTransientTransform accepts transient and identity transforms");
}

void verifySharedCatalogContract(AppDockModel &model, const QString &sandboxRoot)
{
#ifdef Q_OS_MACOS
    Q_UNUSED(sandboxRoot);
    const QString finder = QStringLiteral("/System/Library/CoreServices/Finder.app");
    const QString terminal = QStringLiteral("/System/Applications/Utilities/Terminal.app");
    QStringList pins;
    if (QFileInfo::exists(finder)) pins.append(finder);
    if (QFileInfo::exists(terminal)) pins.append(terminal);
    model.setPinnedTargets(pins);
    model.refreshInstalledCatalog(true);
    const bool changedAgain = model.refreshInstalledCatalog(true);
    check(!changedAgain, "macOS unchanged catalog fingerprint keeps cache warm");

    const QList<DockAppEntry> apps = model.installedApps(400);
    check(!apps.isEmpty(), "macOS shared AppDockModel::installedApps discovers apps");

    QSet<QString> seenTargets;
    int siriCount = 0;
    bool foundFinderPinned = false;
    bool foundFinderBilingual = false;
    for (const DockAppEntry &a : apps) {
        const QString canon = QFileInfo(a.launchTarget).canonicalFilePath();
        const QString key = canon.isEmpty() ? a.launchTarget : canon;
        check(!seenTargets.contains(key), "macOS installedApps contains no duplicate canonical targets");
        seenTargets.insert(key);
        if (a.name.compare(QStringLiteral("Siri"), Qt::CaseInsensitive) == 0) ++siriCount;
        if (a.launchTarget == finder || canon == QFileInfo(finder).canonicalFilePath()) {
            foundFinderPinned = a.pinned;
            foundFinderBilingual = a.keywords.contains(QStringLiteral("访达"))
                || a.keywords.contains(QStringLiteral("finder"), Qt::CaseInsensitive);
        }
    }
    check(siriCount <= 1, "macOS secondaryDedupKey collapses duplicate system Siri entries");
    if (QFileInfo::exists(finder)) {
        check(foundFinderPinned, "macOS external pinned Finder.app is included and marked pinned");
        check(foundFinderBilingual, "macOS Finder.app exposes bilingual keywords");
    }
    if (QFileInfo::exists(terminal)) {
        check(model.isPinned(terminal), "macOS isPinned recognizes pinned Terminal.app");
        model.togglePin(terminal);
        check(!model.isPinned(terminal), "macOS togglePin unpins Terminal.app");
        model.togglePin(terminal);
        check(model.isPinned(terminal), "macOS togglePin re-pins Terminal.app");
    }
#else
    const QString appsDir = sandboxRoot + QStringLiteral("/apps");
    const QString extDir = sandboxRoot + QStringLiteral("/external");
    check(QDir().mkpath(appsDir) && QDir().mkpath(extDir), "create synthetic .desktop dirs");

    const QString alphaPath = appsDir + QStringLiteral("/alpha.desktop");
    const QString alphaDupPath = appsDir + QStringLiteral("/alpha-dup.desktop");
    const QString betaPath = appsDir + QStringLiteral("/beta.desktop");
    const QString gammaPath = appsDir + QStringLiteral("/gamma.desktop");
    const QString extPinnedPath = extDir + QStringLiteral("/pinned-tool.desktop");

    writeDesktopFile(alphaPath, QStringLiteral("Alpha Editor"), QStringLiteral("/bin/true alpha"),
                     QStringLiteral("code;editor;alpha;"), QStringLiteral("Development;"));
    writeDesktopFile(alphaDupPath, QStringLiteral("Alpha Editor"), QStringLiteral("/bin/true alpha"),
                     QStringLiteral("code;editor;"), QStringLiteral("Development;"));
    writeDesktopFile(betaPath, QStringLiteral("Beta Browser"), QStringLiteral("/bin/true beta"),
                     QStringLiteral("web;browser;"), QStringLiteral("Network;"));
    writeDesktopFile(gammaPath, QStringLiteral("Gamma Player"), QStringLiteral("/bin/true gamma"),
                     QStringLiteral("video;audio;"), QStringLiteral("AudioVideo;"));
    writeDesktopFile(extPinnedPath, QStringLiteral("Pinned Utility"), QStringLiteral("/bin/true pin"),
                     QStringLiteral("tool;utility;"), QStringLiteral("Utility;"));

    model.setDesktopSearchDirsForTest({appsDir});
    model.setPinnedTargets({extPinnedPath, alphaDupPath});
    const bool changedAgain = model.refreshInstalledCatalog(true);
    check(!changedAgain, "desktop unchanged catalog fingerprint keeps cache warm");

    const QList<DockAppEntry> apps = model.installedApps(64);
    int alphaCount = 0;
    bool alphaPinned = false;
    bool extFoundPinned = false;
    for (const DockAppEntry &a : apps) {
        if (a.name == QLatin1String("Alpha Editor")) {
            ++alphaCount;
            alphaPinned = a.pinned;
            check(!a.keywords.isEmpty(), "desktop catalog preserves keywords");
        }
        if (a.name == QLatin1String("Pinned Utility")) {
            extFoundPinned = a.pinned;
        }
    }
    check(alphaCount == 1, "desktop deduplication collapses identical Name+Exec entries");
    check(alphaPinned, "desktop deduplication preserves pinned=true across duplicate entries");
    check(extFoundPinned, "desktop resolvePinnedTarget includes external pinned .desktop entry");

    check(model.isPinned(alphaDupPath), "desktop isPinned recognizes pinned entry");
    model.togglePin(alphaDupPath);
    check(!model.isPinned(alphaDupPath), "desktop togglePin unpins entry");
    model.togglePin(alphaDupPath);
    check(model.isPinned(alphaDupPath), "desktop togglePin re-pins entry");
#endif
}

void verifyFourEdgeLauncherAndRail(AppDockModel &model)
{
    QScreen *screen = QGuiApplication::primaryScreen();
    check(screen != nullptr, "primary screen available");
    const QRect b = screen->availableGeometry();

    AppLauncherPopover launcher(&model);
    launcher.setAutoDismissEnabled(false);

    struct EdgeCase {
        AppLauncherWave::RailEdge edge;
        QPoint anchor;
    };
    const EdgeCase cases[] = {
        {AppLauncherWave::RailEdge::Right,  QPoint(b.right() - 6, b.center().y())},
        {AppLauncherWave::RailEdge::Left,   QPoint(b.left() + 6, b.center().y())},
        {AppLauncherWave::RailEdge::Top,    QPoint(b.center().x(), b.top() + 6)},
        {AppLauncherWave::RailEdge::Bottom, QPoint(b.center().x(), b.bottom() - 6)},
    };

    for (const EdgeCase &tc : cases) {
        launcher.reveal(tc.anchor, false, tc.edge);
        pump(25);
        check(launcher.isVisible() && launcher.dockEdge() == tc.edge,
              "AppLauncherPopover docks cleanly on requested screen edge");

        auto *rail = dynamic_cast<AppLauncherWave::AlphabetWaveRail *>(launcher.findChild<QWidget *>(QStringLiteral("launcherWaveRail")));
        check(rail != nullptr && rail->isVisible(), "AlphabetWaveRail is visible on docked launcher");
        check(rail->width() <= 40 && rail->height() > rail->width(),
              "AlphabetWaveRail keeps upright vertical geometry on all 4 edges");
        check(!rail->buckets().isEmpty() && rail->buckets().first().letter == AppLauncherWave::kSectionPinned,
              "AlphabetWaveRail exposes ★ pinned bucket when apps are pinned");
    }

    // Slide-to-select & stay: scrubbing along the rail highlights a bucket without auto-launching/hiding.
    auto *rail = dynamic_cast<AppLauncherWave::AlphabetWaveRail *>(launcher.findChild<QWidget *>(QStringLiteral("launcherWaveRail")));
    check(rail && rail->buckets().size() >= 2, "rail has multiple buckets for scrub interaction");
    const QPointF start(rail->width() * 0.5, 16.0);
    const QPointF end(rail->width() * 0.5, qMax(48.0, rail->height() * 0.65));
    rail->beginExternalScrub(start);
    rail->moveExternalScrub(end);
    rail->endExternalScrub(end);
    pump(25);
    check(launcher.isVisible(), "wave rail release stays open (slide-to-select, tap-to-open)");

    launcher.hide();
    pump(20);
}

void verifyTailscalePageGeometryContract()
{
    SystemStatusMonitor monitor;
    SystemPopover popover(&monitor);
    popover.setAutoDismissEnabled(false);
    popover.showPage(SystemPopover::PageTailscale);
    popover.show();
    pump(20);

    const QByteArray statusPayload = fakeTailscaleStatusJson();
    popover.setTailscaleRunnerForTest([statusPayload](const QStringList &args, Tailscale::Completion done) {
        if (!args.isEmpty() && args.first() == QLatin1String("status")) {
            done({0, statusPayload, {}});
        } else if (!args.isEmpty() && args.first() == QLatin1String("debug")) {
            done({0, QByteArrayLiteral("{\"ExitNodeAllowLANAccess\":false,\"RouteAll\":true,\"ShieldsUp\":false}"), {}});
        } else {
            done({0, {}, {}});
        }
    });

    auto *directBtn = popover.findChild<QPushButton *>(QStringLiteral("tailscaleDirect"));
    check(directBtn != nullptr, "TailscalePage creates #tailscaleDirect button");
    check(eventually([&] {
        auto *title = directBtn->findChild<QLabel *>(QStringLiteral("rowTitle"));
        return directBtn->isEnabled() && title && title->text().startsWith(QStringLiteral("✓ "));
    }), "TailscalePage renders active Direct route checkmark");

    auto *directTitle = directBtn->findChild<QLabel *>(QStringLiteral("rowTitle"));
    check(directTitle != nullptr && directTitle->isVisible(), "Direct route title label is visible");
    const qreal singleLineLimit = QFontMetricsF(directTitle->font(), directTitle).lineSpacing() * 1.9;
    check(directTitle->height() < singleLineLimit,
          "TailscalePage Direct route label stays on a single line without orphan wrap");

    QToolButton *peersTab = nullptr;
    for (auto *btn : popover.findChildren<QToolButton *>()) {
        if (btn->property("tailscaleFocusKey").toString() == QLatin1String("tab:peers")) {
            peersTab = btn;
            break;
        }
    }
    check(peersTab != nullptr && peersTab->isVisible(), "TailscalePage shows Peers tab when peers exist");
    clickWidget(peersTab);
    pump(30);

    auto *peersView = popover.findChild<QWidget *>(QStringLiteral("tailscalePeersView"));
    check(peersView != nullptr && peersView->isVisible(), "TailscalePage switches to Peers view");
    const auto peerCards = peersView->findChildren<QPushButton *>(QStringLiteral("tailscalePeerCard"));
    check(peerCards.size() == 2, "TailscalePage renders peer link cards for all peers");

    popover.hide();
    pump(20);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("FloatingBallContractTest"));
    app.setApplicationName(QStringLiteral("PlatformContract"));

    QString baseDir = (argc > 1 && argv[1] && argv[1][0]) ? QString::fromLocal8Bit(argv[1]) : QString();
    QTemporaryDir tempDir(baseDir.isEmpty() ? QString() : (baseDir + QStringLiteral("/platform-contract-XXXXXX")));
    check(tempDir.isValid(), "create isolated contract test sandbox");

    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tempDir.path() + QStringLiteral("/cfg"));
    UiLanguage::install(QLocale(QLocale::Chinese, QLocale::China));

    try {
        verifyPlatformCapabilitiesAndUiKit();

        AppDockModel model;
        verifySharedCatalogContract(model, tempDir.path());
        verifyFourEdgeLauncherAndRail(model);
        verifyTailscalePageGeometryContract();
        model.clearDesktopSearchDirsForTest();
    } catch (const std::exception &e) {
        std::fprintf(stderr, "Platform contract test aborted: %s\n", e.what());
        return 1;
    }

    std::printf("ALL CROSS-PLATFORM CONTRACT CHECKS PASSED\n");
    return 0;
}
