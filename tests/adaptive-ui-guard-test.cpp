// By default the real offscreen surfaces run in 36 locale/font/width combinations.
// Optional selectors such as --locale de_DE --font-scale 1.5 --width 360 isolate a failure.
// CTest repeats the same matrix in fresh processes at each independent display scale.
// --update-captures <directory beneath test-data root> audits/captures only real
// recommended/critical surfaces in both app-local Light and Dark palettes.
#include "adaptive-ui-audit.h"
#include "adaptive-update-audit.h"
#include "adaptive_ui.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "floatingball.h"
#include "quickdeck.h"
#include "systempopover.h"
#include "systempopover_widgets.h"
#include "uilanguage.h"

#include <QApplication>
#include <QAbstractButton>
#include <QMenu>
#include <QDialog>
#include <QFontMetricsF>
#include <QHash>
#include <QProcess>
#include <QNetworkReply>
#include <QPixmap>
#include <QStandardPaths>
#include <QStyleHints>
#include <QPalette>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace {
QtMessageHandler previousMessageHandler = nullptr;
void offscreenMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    // These three known QPA capability messages repeat for every modal fixture.
    // Retain every other Qt diagnostic and all independent Audit failures.
    if (type == QtWarningMsg &&
        (message == QStringLiteral("This plugin does not support propagateSizeHints()") ||
         message == QStringLiteral("This plugin does not support raise()") ||
         message == QStringLiteral("This plugin does not support setting window masks"))) return;
    if (previousMessageHandler) previousMessageHandler(type, context, message);
    else QTextStream(stderr) << qFormatLogMessage(type, context, message) << '\n';
}
}

class AdaptiveUiGuardTest {
    AdaptiveGuard::Audit audit;
    QString locale;
    qreal fontScale = 1.;
    int width = 360;
    QString screenshots;

    const QFont originalFont = QApplication::font();
    enum Copy { Save, Cancel, ClipboardTitle, DeckTitle, Minimize, All,
                HotspotTitle, BluetoothTitle, CellularTitle, NotificationsTitle };

    QString expected(Copy role) const
    {
        static constexpr const char *sources[]{
            "保存", "取消", "触控剪贴板", "触控快捷甲板", "最小化", "全部",
            "个人热点", "蓝牙", "4G 网络", "通知中心"
        };
        return UiLanguage::text(sources[role]);
    }
    template<class Widget>
    void displayed(QWidget *root, const QString &name, Copy role)
    {
        const auto *widget = root->findChild<Widget *>(name);
        audit.require(widget && widget->isVisibleTo(root) && !expected(role).isEmpty() &&
                      widget->text() == expected(role), "displayed translation: " + name);
    }
    void noBackends(QWidget *root)
    {
        const auto processes = root->findChildren<QProcess *>();
        audit.require(processes.isEmpty(), "offscreen fixtures created no external backend processes");
        audit.require(root->findChildren<QNetworkReply *>().isEmpty(),
                      "offscreen fixtures created no backend network requests");
    }
    int rowsIn(QVBoxLayout *layout, const QString &role) const
    {
        int count = 0;
        for (int i = 0; i < layout->count(); ++i) {
            auto *widget = layout->itemAt(i)->widget();
            if (!widget) continue;
            count += widget->objectName() == role;
            count += widget->findChildren<QWidget *>(role).size();
        }
        return count;
    }
    void hotspotFixture(SystemPopover &pop)
    {
        pop.m_hsSsid = AdaptiveGuard::sample(locale);
        pop.m_hsPassword = "DeterministicFixture42";
        pop.m_hsActive = true; pop.m_hsActiveBand = "5GHz";
        pop.m_hsClients.clear();
        for (int i = 0; i < 6; ++i)
            pop.m_hsClients.append({QStringLiteral("192.0.2.%1").arg(i+20),
                                   QStringLiteral("02:00:00:00:00:%1").arg(i), AdaptiveGuard::sample(locale)});
        pop.rebuildHotspotView();
        pop.syncHomeFromSnapshot();
    }
    void inspect(QWidget *root, const QString &name)
    {
        audit.panel(root, width, name, screenshots);
    }
    void settings()
    {
        FloatingBall ball;
        bool visited = false;
        // Inspect the dialog made by the application's actual modal entry point.
        // The timer is dispatched by QDialog::exec(), after construction.
        QTimer::singleShot(0, &ball, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            audit.require(dialog && dialog->objectName() == "floatingballSettings",
                          "actual Settings dialog entered");
            if (!dialog) {
                for (auto *w : QApplication::topLevelWidgets())
                    if (auto *d = qobject_cast<QDialog *>(w)) d->reject();
                return;
            }
            visited = true;
            audit.require(dialog->findChild<QWidget *>("ballDiameter") &&
                          dialog->findChild<QWidget *>("screenshotExecutable") &&
                          dialog->findChild<QWidget *>("recordingExecutable"),
                          "Settings includes appearance and both capture command editors");
            inspect(dialog, "Settings-full");
            AdaptiveGuard::auditUpdateCard(audit, dialog, AdaptiveGuard::UpdateState::Idle, false);
            displayed<QPushButton>(dialog, "settingsSave", Save);
            displayed<QPushButton>(dialog, "settingsCancel", Cancel);
            noBackends(dialog);
            // Every scroll child is audited, including controls initially below
            // the viewport. No Save/Reset click, audio edit or external action.
            dialog->reject();
        });
        ball.showSettings();
        audit.require(visited, "Settings callback completed");
    }
    void populate(SystemPopover &pop, SystemStatusMonitor &monitor)
    {
        const QString data = AdaptiveGuard::sample(locale);
        SystemStatusSnapshot snapshot;
        snapshot.volumeAvailable = true; snapshot.volumePercent = 73;
        snapshot.brightnessAvailable = true; snapshot.brightnessPercent = 64;
        snapshot.batteryPresent = true; snapshot.batteryPercent = 89;
        snapshot.networkConnected = true; snapshot.networkText = data;
        snapshot.bluetoothAvailable = true; snapshot.bluetoothPowered = true;
        snapshot.powerProfile = "balanced";
        monitor.setSnapshotForTest(snapshot);
        // Supply an icon to skip host application/icon catalog lookups in every row.
        QPixmap notificationIcon(16, 16);
        notificationIcon.fill(Qt::blue);
        for (int i = 0; i < 8; ++i) {
            NotificationItem item;
            item.icon = QIcon(notificationIcon);
            item.seqId = i+1; item.appName = data;
            item.summary = QStringLiteral("%1 %2").arg(data).arg(i+1);
            item.body = data + QStringLiteral(" — 0123456789 / Ångström café Ελληνικά العربية");
            monitor.pushNotification(item);
        }
        QList<SystemPopover::WifiEntry> wifi;
        QList<SystemPopover::BluetoothDevice> bluetooth;
        for (int i = 0; i < 8; ++i) {
            SystemPopover::WifiEntry entry;
            entry.ssid = data + QString::number(i);
            entry.signal = 90-i*5; entry.security = "WPA3";
            entry.rate = "1200 Mbit/s"; entry.freq = "5180 MHz";
            entry.active = i == 0; entry.saved = i < 3;
            entry.savedUuid = QStringLiteral("fixture-%1").arg(i);
            wifi.append(entry);
            SystemPopover::BluetoothDevice device;
            device.name = data + QString::number(i);
            device.address = QStringLiteral("02:00:00:00:00:%1").arg(i, 2, 16, QLatin1Char('0'));
            device.connected = i == 0; device.batteryPercent = 83; device.iconType = "audio-headphones";
            bluetooth.append(device);
        }
        pop.m_wifiIp = "192.0.2.10";
        pop.rebuildWifiList(true, wifi);
        pop.rebuildBluetoothList(true, bluetooth);
        pop.m_wwanAvailable = true; pop.m_wwanEnabled = true; pop.m_wwanConnected = true;
        pop.m_cellOperator = data; pop.m_cellTech = "5G";
        pop.m_cellStateText = data; pop.m_cellModemModel = data;
        pop.m_cellIp = "2001:db8:1234:5678::abcd"; pop.m_cellSignal = 92;
        pop.rebuildCellularView();
        hotspotFixture(pop);
        pop.m_mhReachable = true;
        SystemPopover::MihomoGroup group;
        group.name = data; group.type = "Selector";
        for (int i = 0; i < 8; ++i) group.nodes.append({data + QString::number(i), 25+i});
        group.now = group.nodes.first().name;
        pop.m_mhGroups = {group}; pop.m_mhSelectedGroup = group.name;
        pop.rebuildMihomoView();
        pop.rebuildNotificationsView();
        pop.setMprisPreviewForTest(data, data + " / Ångström", true);
        audit.require(monitor.notifications().size() == 8, "8 notification fixtures retained");
        pop.applyAudioVisuals(73, false, true);
        pop.m_brightnessSlider->setValue(64); // CapsuleSlider programmatic setter never calls onValueChanged.
        pop.m_brightnessSlider->setBadgeText(QStringLiteral("64%"));
        pop.m_brightnessSlider->show();
        pop.m_desktopQuickCol->hide();
    }
    void system()
    {
        SystemStatusMonitor monitor;
        SystemPopover pop(&monitor);
        pop.setAutoDismissEnabled(false);
        int audioChanges = 0, brightnessChanges = 0;
        QObject::connect(&pop, &SystemPopover::audioStateChanged, &pop, [&] { ++audioChanges; });
        QObject::connect(&pop, &SystemPopover::brightnessStateChanged, &pop, [&] { ++brightnessChanges; });
        populate(pop, monitor);
        for (int i = SystemPopover::PageHome; i <= SystemPopover::PageNotifications; ++i) {
            pop.showPage(static_cast<SystemPopover::Page>(i));
            audit.require(pop.currentPage() == i && pop.m_stack->currentIndex() == i,
                          "actual SystemPopover page selected");
            if (i == SystemPopover::PageHome || i == SystemPopover::PageHotspot) hotspotFixture(pop);
            pop.m_netStatsTimer->stop();
            pop.m_netStatusRefreshDebounce->stop();
            inspect(&pop, QStringLiteral("SystemPopover-page-%1").arg(i));
            if (i == SystemPopover::PageHotspot || i == SystemPopover::PageBluetooth ||
                i == SystemPopover::PageCellular || i == SystemPopover::PageNotifications) {
                const Copy role = i == SystemPopover::PageHotspot ? HotspotTitle :
                    i == SystemPopover::PageBluetooth ? BluetoothTitle :
                    i == SystemPopover::PageCellular ? CellularTitle : NotificationsTitle;
                audit.require(pop.m_titleLbl->isVisibleTo(&pop) && pop.m_titleLbl->text() == expected(role),
                              "displayed SystemPopover page translation");
            }
            if (i == SystemPopover::PageWifi)
                audit.require(rowsIn(pop.m_wifiListLayout, "rowBtn") == 8, "8 Wi-Fi rows rendered");
            if (i == SystemPopover::PageBluetooth)
                audit.require(rowsIn(pop.m_btListLayout, "rowBtn") == 8, "8 Bluetooth rows rendered");
            if (i == SystemPopover::PageHotspot)
                audit.require(rowsIn(pop.m_hsClientsLayout, "rowBtn") == 6, "6 hotspot clients rendered");
            if (i == SystemPopover::PageCellular)
                audit.require(pop.m_cellOpLbl->isVisibleTo(&pop) &&
                              pop.m_cellOpLbl->accessibleName() == AdaptiveGuard::sample(locale) + " · 5G",
                              "populated cellular operator displayed with full identity");
            if (i == SystemPopover::PageMihomo)
                audit.require(rowsIn(pop.m_mhNodeListLayout, "rowBtn") == 8, "8 proxy nodes rendered");
            if (i == SystemPopover::PageNotifications)
                audit.require(rowsIn(pop.m_notifListLayout, "notifCardBtn") == 8, "8 notification cards rendered");
            noBackends(&pop);
            audit.require(audioChanges == 0 && brightnessChanges == 0,
                          "SystemPopover fixture/paint emitted no hardware control changes");
            audit.require(!pop.m_volumeDebounce->isActive() && !pop.m_brightnessDebounce->isActive(),
                          "SystemPopover fixtures scheduled no audio/brightness writes");
            if (i == SystemPopover::PageHome) {
                AdaptiveGuard::auditUpdateHome(audit, &pop, AdaptiveGuard::UpdateState::Idle);
                audit.require(pop.m_volumeSlider->value() == 73 && pop.m_brightnessSlider->value() == 64 &&
                              pop.m_brightnessSlider->isVisibleTo(&pop), "home audio/brightness fixture displayed");
                audit.require(pop.m_mprisCard->isVisibleTo(&pop) &&
                              pop.m_mprisTitleLbl->accessibleName() == AdaptiveGuard::sample(locale),
                              "populated media preview displayed with full title identity");
                const auto badge = [&](CapsuleSlider *slider, const QString &expectedText) {
                    audit.require(slider->badgeText() == expectedText, "actual painted badge text");
                    audit.text(slider, slider->badgeText(), slider->badgeRect(), Qt::AlignCenter, slider->badgeFont());
                };
                badge(pop.m_volumeSlider, QStringLiteral("73%"));
                badge(pop.m_brightnessSlider, QStringLiteral("64%"));
                pop.applyAudioVisuals(100, false, true);
                badge(pop.m_volumeSlider, QStringLiteral("100%"));
                pop.applyAudioVisuals(0, true, true);
                AdaptiveGuard::settle();
                badge(pop.m_volumeSlider, UiLanguage::text("静音"));
                pop.applyAudioVisuals(73, false, true);
            }
            if (i == SystemPopover::PageHotspot) {
                pop.setHotspotEditMode(true);
                inspect(&pop, "SystemPopover-hotspot-edit");
                pop.setHotspotEditMode(false);
            }
            if (i == SystemPopover::PageWifi) {
                SystemPopover::WifiEntry entry;
                entry.ssid = AdaptiveGuard::sample(locale); entry.security = "WPA3";
                pop.showWifiPasswordPrompt(entry, AdaptiveGuard::sample(locale));
                inspect(&pop, "SystemPopover-wifi-password");
                pop.hideWifiPasswordPrompt();
            }
        }
        pop.m_netStatsTimer->stop();
        pop.m_netStatusRefreshDebounce->stop();
    }
    void updates(const QString &captureDir = {}, const QString &theme = {})
    {
        using AdaptiveGuard::UpdateState;
        const QList<UpdateState> states = captureDir.isEmpty()
            ? QList<UpdateState>{UpdateState::Current, UpdateState::Recommended,
                                 UpdateState::Critical, UpdateState::Ignored}
            : QList<UpdateState>{UpdateState::Recommended, UpdateState::Critical};
        for (const auto state : states) {
            AdaptiveGuard::seedUpdate(audit, state);
            FloatingBall ball;
            // Use the orb's own lazy Control Center so clicking its real badge
            // exercises the production signal connection and modal entry point.
            auto *pop = ball.systemPopover();
            pop->setAutoDismissEnabled(false);
            populate(*pop, *ball.statusMonitor());
            pop->showPage(SystemPopover::PageHome);
            pop->m_netStatsTimer->stop();
            pop->m_netStatusRefreshDebounce->stop();
            const QString name = QStringLiteral("Update-%1").arg(AdaptiveGuard::updateStateName(state));
            inspect(pop, name + "-ControlCenter");
            AdaptiveGuard::auditUpdateHome(audit, pop, state);
            noBackends(pop);
            const QString evidence = QStringLiteral("%1-%2-font%3-width%4-dpr%5-%6")
                .arg(locale, theme).arg(fontScale).arg(width).arg(qApp->devicePixelRatio())
                .arg(AdaptiveGuard::updateStateName(state));
            if (!captureDir.isEmpty()) {
                AdaptiveGuard::captureUpdate(audit, pop, pop, captureDir, evidence + "-ControlCenter");
                if (state == UpdateState::Critical)
                    AdaptiveGuard::captureUpdate(audit, pop,
                        pop->findChild<QWidget *>("criticalUpdateBanner"), captureDir, evidence + "-Banner");
            }
            bool visited = false;
            QTimer::singleShot(0, &ball, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                audit.require(dialog && dialog->objectName() == "floatingballSettings",
                              "production update route enters actual Settings dialog");
                if (!dialog) return;
                visited = true;
                // Allow the production entry point's queued scroll-to-card to
                // run before checking the destination. Audit::accessibility may
                // subsequently move focus/scroll through the whole dialog.
                dialog->resize(width, dialog->height());
                AdaptiveGuard::settle();
                AdaptiveGuard::auditUpdateCard(audit, dialog, state, AdaptiveGuard::updateAvailable(state));
                if (!captureDir.isEmpty() && state == UpdateState::Critical)
                    AdaptiveGuard::captureUpdate(audit, dialog, dialog, captureDir, evidence + "-Settings");
                inspect(dialog, name + "-Settings");
                displayed<QPushButton>(dialog, "settingsSave", Save);
                displayed<QPushButton>(dialog, "settingsCancel", Cancel);
                noBackends(dialog);
                if (!captureDir.isEmpty())
                    AdaptiveGuard::captureUpdate(audit, dialog, dialog->findChild<QWidget *>("updateCard"),
                                                 captureDir, evidence + "-SettingsCard");
                dialog->reject();
            });
            if (AdaptiveGuard::updateAvailable(state)) {
                auto *badge = pop->findChild<QAbstractButton *>("updateBadge");
                if (badge && badge->isVisibleTo(pop) && badge->isEnabled()) badge->click();
            } else ball.showSettings();
            audit.require(visited, "actual Settings entry completed for " + name);
            pop->m_netStatsTimer->stop();
            pop->m_netStatusRefreshDebounce->stop();
        }
    }
    void clipboard()
    {
        ClipboardBubble bubble;
        audit.require(!bubble.isRecordingEnabled(), "clipboard recording disabled in isolated settings");
        for (int i = 0; i < 12; ++i)
            audit.require(bubble.recordText(AdaptiveGuard::sample(locale) + QString::number(i), i < 2),
                          "clipboard fixture admitted");
        QImage image(80, 60, QImage::Format_RGB32); image.fill(Qt::blue);
        audit.require(bubble.admitItem({AdaptiveGuard::sample(locale), image, false}), "clipboard image fixture");
        bubble.m_scratchRow->show();
        bubble.m_scratchEdit->setText(AdaptiveGuard::sample(locale));
        audit.require(bubble.m_list->count() == 13, "clipboard nonempty list includes image and pinned text");
        inspect(&bubble, "ClipboardBubble-populated");
        displayed<QLabel>(&bubble, "clipTitle", ClipboardTitle);
        auto *representative = bubble.findChild<QLineEdit *>("clipFilterEdit");
        audit.require(representative && representative->isVisibleTo(&bubble), "real font representative exists");
        if (representative) {
            const QFontMetricsF actual(representative->font());
            const QFontMetricsF base(originalFont);
            const QFontMetricsF scaled(QApplication::font());
            const QString probe = QStringLiteral("MMMMmmmm0123456789");
            const qreal ratio = actual.horizontalAdvance(probe) / base.horizontalAdvance(probe);
            audit.require(std::abs(actual.horizontalAdvance(probe) - scaled.horizontalAdvance(probe)) < .5 &&
                          std::abs(actual.height() - scaled.height()) < .5,
                          "application font metrics reached real filter widget");
            audit.require(fontScale == 1. ? std::abs(ratio - 1.) < .02 : ratio > 1. + (fontScale - 1.) * .6,
                          "representative font has significant requested scale change");
        }
        noBackends(&bubble);
    }
    void quickDeck()
    {
        QuickDeck deck;
        // accept* uses QSignalBlocker and never schedules a system setter.
        deck.acceptVolume(deck.m_volumeRevision, 73, false, true);
        deck.acceptBrightness(deck.m_brightnessRevision, 64, true);
        audit.require(!deck.m_volumeDebounce->isActive() && !deck.m_brightnessDebounce->isActive(),
                      "fixture audio/brightness writes not scheduled");
        int hardwareChanges = 0;
        QObject::connect(&deck, &QuickDeck::audioStateChanged, &deck, [&] { ++hardwareChanges; });
        QObject::connect(&deck, &QuickDeck::brightnessStateChanged, &deck, [&] { ++hardwareChanges; });
        inspect(&deck, "QuickDeck-populated");
        audit.require(hardwareChanges == 0, "painting QuickDeck emitted no hardware control changes");
        // Each utility remains available directly or through its original
        // overflow bar's menu. Do not activate real system commands here.
        int utilities = 0;
        for (auto *button : deck.findChildren<QToolButton *>()) {
            auto *bar = dynamic_cast<AdaptiveUi::AdaptiveOverflowBar *>(button->parentWidget());
            if (!bar || button->property("tileId").toString().isEmpty()) continue;
            ++utilities;
            bool reachable = button->isVisibleTo(&deck);
            for (const auto *menu : bar->findChildren<QMenu *>()) {
                for (const auto *action : menu->actions())
                    reachable |= action->isVisible() && action->isEnabled() && action->text() == button->text();
            }
            audit.require(reachable, "QuickDeck utility inaccessible: " + button->text());
        }
        audit.require(utilities == 4, "all QuickDeck utility actions constructed");
        displayed<QLabel>(&deck, "deckTitle", DeckTitle);
        displayed<QToolButton>(&deck, "deckMinimizeWindow", Minimize);
        audit.require(deck.m_volumeSlider->value() == 73 && deck.m_volumeValue->text() == "73%" &&
                      deck.m_brightnessSlider->value() == 64 && deck.m_brightnessValue->text() == "64%" &&
                      deck.m_brightnessRow->isVisibleTo(&deck), "QuickDeck audio/brightness values displayed");
        audit.require(!deck.m_volumeDebounce->isActive() && !deck.m_brightnessDebounce->isActive(),
                      "painting QuickDeck scheduled no audio/brightness writes");
        noBackends(&deck);
    }
    void launcher()
    {
        AppLauncherPopover launcher(nullptr);
        launcher.setAutoDismissEnabled(false);
        launcher.m_liveRefreshTimer->stop();
        QList<DockAppEntry> entries;
        const QStringList categories{"Development", "Network", "AudioVideo", "Office", "Utility", "Game", "System"};
        for (int i = 0; i < 28; ++i) {
            DockAppEntry entry;
            entry.id = QStringLiteral("fixture-%1.desktop").arg(i);
            entry.name = AdaptiveGuard::sample(locale) + QString::number(i / 2); // Duplicate names are valid.
            entry.genericName = AdaptiveGuard::sample(locale);
            entry.categories = {categories[i % categories.size()]};
            entry.running = i < 3; entry.pinned = i < 2;
            entries.append(entry);
        }
        launcher.m_allApps = entries;
        launcher.rebuildCategoryBar();
        launcher.applyFilter();
        audit.require(launcher.visibleAppCount() == 28, "launcher populated with 28 real tiles");
        inspect(&launcher, "Launcher-populated");
        bool allDisplayed = false;
        for (auto *pill : launcher.findChildren<QToolButton *>("catPill"))
            allDisplayed |= pill->isVisibleTo(&launcher) && pill->text() == expected(All);
        audit.require(allDisplayed, "launcher All category displays actual catalog text");
        const auto tiles = launcher.findChildren<QToolButton *>("appTile");
        audit.require(!tiles.isEmpty() && tiles.size() == entries.size(), "all 28 launcher tiles constructed");
        QHash<QString, int> expectedIdentities, actualIdentities;
        for (const auto &entry : entries) ++expectedIdentities[entry.name];
        for (auto *tile : tiles) {
            const QString full = tile->accessibleName();
            ++actualIdentities[full];
            const QString detail = QStringLiteral("%1 · %2").arg(full, AdaptiveGuard::sample(locale));
            audit.require(expectedIdentities.contains(full) &&
                          tile->toolTip() == QStringLiteral("<qt>%1</qt>").arg(detail.toHtmlEscaped()),
                          "launcher tile preserves full accessible and tooltip identity: " + full);
            auto *caption = tile->findChild<QLabel *>("appTileCaption");
            audit.require(caption && caption->isVisibleTo(&launcher) && !caption->text().isEmpty(),
                          "launcher actual rendered caption exists");
            if (caption) {
                audit.require(caption->accessibleName() == full && caption->toolTip() == full,
                              "caption retains full identity including duplicate names");
                // Audit::panel inspects this real QLabel's rendered text and paint rect.
                // The production elision binding owns the caption, including ellipses.
                const int available = qMax(0, caption->contentsRect().width() -
                    2 * caption->margin() - qMax(0, caption->indent()));
                audit.require(caption->text() == AdaptiveUi::elidedDataText(
                                  QFontMetricsF(caption->font(), caption), full, available),
                              "real caption displays production elision of full identity");
            }
        }
        audit.require(actualIdentities == expectedIdentities, "launcher identity multiset retains duplicate names");
        noBackends(&launcher);
    }
public:
    int run(const QStringList &locales, const QList<qreal> &scales, const QList<int> &widths,
            const QString &captureDir, qreal expectedDpi, const QString &updateCaptures = {})
    {
        screenshots = captureDir;
        const QLocale originalLocale;
        // originalFont is captured before any row. Never compound scaling across runs.
        int rows = 0;
        for (const auto &lang : locales) for (qreal scale : scales) for (int w : widths) {
            locale = lang; fontScale = scale; width = w;
            QFont scaledFont(originalFont);
            if (originalFont.pointSizeF() > 0.) scaledFont.setPointSizeF(originalFont.pointSizeF() * scale);
            else scaledFont.setPixelSize(qMax(1, qRound(originalFont.pixelSize() * scale)));
            QApplication::setFont(scaledFont); // Exactly once per row, before constructing any window.
            const bool translated = UiLanguage::install(QLocale(locale));
            audit.context = QStringLiteral("locale=%1/font=%2/width=%3/dpr=%4")
                .arg(locale).arg(scale).arg(w).arg(qApp->devicePixelRatio());
            const int before = audit.failures;
            const int panelsBefore = audit.panels;
            const int textsBefore = audit.texts;
            audit.require(translated, "actual application translation catalog installed");
            if (locale != QStringLiteral("zh_CN"))
                audit.require(expected(ClipboardTitle) != QStringLiteral("触控剪贴板"),
                              "catalog translates a real surface title");
            audit.require(std::abs(qApp->devicePixelRatio()-expectedDpi) < .02,
                          "independent DPI process matches requested DPR");
            audit.require(AdaptiveGuard::sample(locale) != AdaptiveGuard::sample("invalid") || locale == "en_US",
                          "locale changes actual fixture text");
            if (updateCaptures.isEmpty()) {
                AdaptiveGuard::seedUpdate(audit, AdaptiveGuard::UpdateState::Idle);
                settings(); system(); clipboard(); quickDeck(); launcher();
                updates();
                audit.require(audit.panels - panelsBefore == 21,
                              "13 existing panels plus 8 real update states per matrix row");
            } else {
                const QPalette originalPalette = QApplication::palette();
                const auto originalScheme = QApplication::styleHints()->colorScheme();
                for (bool dark : {false, true}) {
                    // Application-only Qt appearance; never changes host settings.
                    QApplication::styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
                    QPalette palette(originalPalette);
                    palette.setColor(QPalette::Window, dark ? QColor("#1c2029") : QColor("#f4f6fb"));
                    palette.setColor(QPalette::WindowText, dark ? QColor("#f4f6fb") : QColor("#202632"));
                    palette.setColor(QPalette::Base, dark ? QColor("#242a36") : QColor("#ffffff"));
                    palette.setColor(QPalette::Text, palette.color(QPalette::WindowText));
                    palette.setColor(QPalette::Button, palette.color(QPalette::Base));
                    palette.setColor(QPalette::ButtonText, palette.color(QPalette::WindowText));
                    QApplication::setPalette(palette);
                    updates(updateCaptures, dark ? "Dark" : "Light");
                }
                QApplication::setPalette(originalPalette);
                QApplication::styleHints()->setColorScheme(originalScheme);
                audit.require(audit.panels - panelsBefore == 8,
                              "both real update surfaces captured for two urgencies in Light and Dark");
            }
            audit.require(audit.texts > textsBefore, "nonempty actual text audit collection per row");
            ++rows;
            QTextStream(stdout) << "ROW " << audit.context << " panels=" << audit.panels-panelsBefore
                << " text=" << audit.texts-textsBefore << " failures=" << audit.failures-before << '\n';
        }
        QTextStream(stdout) << "TOTAL rows=" << rows << " panels=" << audit.panels
            << " checks=" << audit.checks << " text=" << audit.texts << " lines=" << audit.lines
            << " ancestor-clips=" << audit.clipChecks << " sibling-pairs=" << audit.siblingPairs
            << " scroll-reachability=" << audit.scrollChecks << " paints=" << audit.paints
            << " accessible-controls=" << audit.accessibleControls << " keyboard-visits=" << audit.keyboardVisits
            << " failures=" << audit.failures << '\n';
        QApplication::setFont(originalFont);
        UiLanguage::install(originalLocale);
        return audit.failures ? 1 : 0;
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    previousMessageHandler = qInstallMessageHandler(offscreenMessage);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName(QStringLiteral("FloatingBall"));
    app.setApplicationName(QStringLiteral("FloatingBall"));
    const QStringList args = app.arguments();
    if (args.size() < 2 || !QDir::isAbsolutePath(args[1])) return 2;
    QList<qreal> scales{1., 1.25, 1.5}; QList<int> widths{360, 600};
    QStringList locales{"zh_CN", "zh_TW", "en_US", "ja_JP", "ko_KR", "de_DE"};
    QString screenshots, updateCaptures;
    qreal expectedDpi = qEnvironmentVariable("QT_SCALE_FACTOR", "1").toDouble();
    for (int i = 2; i < args.size(); i += 2) {
        if (i+1 == args.size()) return 2;
        const QString value = args[i+1];
        bool ok = true;
        if (args[i] == "--locale") {
            if (!locales.contains(value)) return 2;
            locales = {value};
        } else if (args[i] == "--font-scale") {
            const qreal scale = value.toDouble(&ok);
            if (!ok || !scales.contains(scale)) return 2;
            scales = {scale};
        } else if (args[i] == "--width") {
            const int width = value.toInt(&ok);
            if (!ok || !widths.contains(width)) return 2;
            widths = {width};
        } else if (args[i] == "--screenshots") screenshots = value;
        else if (args[i] == "--update-captures") updateCaptures = value;
        else if (args[i] == "--dpi") { expectedDpi = value.toDouble(&ok); if (!ok || expectedDpi <= 0) return 2; }
        else return 2;
    }
    if (!QDir().mkpath(args[1])) return 2;
    QTemporaryDir scratch(QDir(args[1]).filePath("adaptive-ui-XXXXXX"));
    if (!scratch.isValid()) return 2;
    for (const QString &directory : {screenshots, updateCaptures}) if (!directory.isEmpty()) {
        const QString canonicalRoot = QFileInfo(args[1]).canonicalFilePath() + '/';
        if (!QDir::isAbsolutePath(directory) || !QDir().mkpath(directory) ||
            !QFileInfo(directory).canonicalFilePath().startsWith(canonicalRoot)) return 2;
    }
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, scratch.path());
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "FloatingBall", "FloatingBall");
        settings.setValue("dock/initialized", true);
        settings.setValue("ball/ringLayoutVersion", 4);
        settings.setValue("ball/multiScreenEnabled", false);
        settings.setValue("clipboard/enabled", false);
        settings.sync();
        if (settings.status() != QSettings::NoError ||
            !QFileInfo(settings.fileName()).absoluteFilePath().startsWith(scratch.path() + '/')) return 2;
    }
    AdaptiveUiGuardTest test;
    return test.run(locales, scales, widths, screenshots, expectedDpi, updateCaptures);
}
