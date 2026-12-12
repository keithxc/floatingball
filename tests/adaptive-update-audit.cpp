#include "adaptive-update-audit.h"
#include "adaptive-ui-audit.h"
#include "release_update.h"
#include "release_update_checker.h"
#include "uilanguage.h"

#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QDir>
#include <QFontMetricsF>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QNetworkReply>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTranslator>
#include <QVersionNumber>
#include <QWidget>
#include <QtMath>
#include <limits>

namespace AdaptiveGuard {
namespace {
QSettings preferences()
{
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope,
                     QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
}

QString nextPatchTag(QString current)
{
    if (current.startsWith(QLatin1Char('v'))) current.remove(0, 1);
    const auto version = QVersionNumber::fromString(current);
    if (version.segmentCount() != 3 || version.microVersion() == std::numeric_limits<int>::max())
        return {};
    return QStringLiteral("v%1.%2.%3").arg(version.majorVersion())
        .arg(version.minorVersion()).arg(version.microVersion() + 1);
}

ReleaseUpdate::Release releaseFixture(UpdateState state, const QString &current)
{
    ReleaseUpdate::Release release;
    release.tag = (state == UpdateState::Current ? current : nextPatchTag(current)).toStdString();
    release.url = ReleaseUpdate::safeUrl({}, release.tag);
    release.publishedAt = "2026-12-12T10:00:00Z";
    release.urgency = state == UpdateState::Critical
        ? ReleaseUpdate::Urgency::Critical : ReleaseUpdate::Urgency::Recommended;
    release.notice = "Improved reliability and clearer controls.";
    release.summary = "Reliability improvements for your everyday workspace.";
    release.localized = {
        {"en", release.notice},
        {"zh-CN", "提升稳定性，让操作更清晰。"},
        {"zh-TW", "提升穩定性，讓操作更清楚。"},
        {"ja", "安定性と操作の分かりやすさを改善しました。"},
        {"ko", "안정성과 조작 편의성을 개선했습니다."},
        {"de", "Mehr Stabilität und übersichtlichere Bedienelemente."}
    };
    if (state == UpdateState::Critical) {
        release.notice = "Security update: fixes a vulnerability. Update now to protect your data.";
        release.summary = release.notice;
        release.localized = {
            {"en", release.notice},
            {"zh-CN", "安全更新：修复安全漏洞。请立即更新以保护数据。"},
            {"zh-TW", "安全性更新：修正安全漏洞。請立即更新以保護資料。"},
            {"ja", "セキュリティ更新：脆弱性を修正しました。データを保護するため、今すぐ更新してください。"},
            {"ko", "보안 업데이트: 취약점을 수정했습니다. 데이터를 보호하려면 지금 업데이트하세요."},
            {"de", "Sicherheitsupdate: behebt eine Sicherheitslücke. Aktualisieren Sie jetzt, um Ihre Daten zu schützen."}
        };
    }
    return release;
}

bool visible(QWidget *widget, QWidget *root)
{
    return widget && widget->isVisibleTo(root) && !widget->isHidden();
}

bool labelContains(QWidget *root, const QString &text)
{
    for (auto *label : root->findChildren<QLabel *>())
        if (visible(label, root) && label->text().contains(text)) return true;
    return false;
}

void control(Audit &audit, QAbstractButton *button, QWidget *root, const QString &name)
{
    audit.require(visible(button, root) && button->isEnabled(), name + " visible and enabled");
    if (!button) return;
    auto *iface = QAccessible::queryAccessibleInterface(button);
    audit.require(iface && !iface->text(QAccessible::Name).trimmed().isEmpty() &&
                  !iface->text(QAccessible::Description).trimmed().isEmpty() && iface->actionInterface(),
                  name + " exposes a named, described accessible action");
    audit.require(button->focusPolicy() != Qt::NoFocus, name + " keyboard focusable");
}

void notice(Audit &audit, QWidget *root)
{
    auto *checker = ReleaseUpdateChecker::instance();
    const auto &release = checker->latest();
    audit.require(release.has_value(), "production checker retains fixture release");
    if (!release) return;
    const QString expected = QString::fromStdString(
        ReleaseUpdate::resolveNotice(*release, QLocale().name().toStdString()));
    auto *editor = root->findChild<QPlainTextEdit *>(QStringLiteral("updateNotice"));
    audit.require(editor && visible(editor, root) && !expected.isEmpty() && editor->toPlainText() == expected,
                  "complete localized release notice displayed: " + expected);
    if (QLocale().language() != QLocale::English)
        audit.require(expected != QString::fromStdString(release->notice),
                      "fixture notice resolved to the requested non-English locale");
    if (!editor) return;
    audit.require(editor->isReadOnly(), "untrusted release notice is read-only plain text");
    // Inspect the actual production editor's laid-out lines, including every
    // line below its viewport. Scroll range is measured without scrolling away
    // a failing line or replacing the real editor with a test-built label.
    const int available = editor->viewport()->width();
    const qreal margin = editor->document()->documentMargin();
    int lines = 0;
    for (auto block = editor->document()->begin(); block.isValid(); block = block.next()) {
        auto *layout = block.layout();
        audit.require(layout && layout->lineCount() > 0, "release notice block has painted lines");
        if (!layout) continue;
        for (int i = 0; i < layout->lineCount(); ++i) {
            const auto line = layout->lineAt(i);
            ++lines; ++audit.lines;
            audit.require(line.naturalTextWidth() <= available - 2 * margin + 1,
                          "release notice native text line fits editor viewport");
            audit.require(line.height() <= editor->viewport()->height(),
                          "release notice viewport fits a complete line");
        }
    }
    ++audit.texts;
    audit.require(lines > 0 && editor->document()->toPlainText() == expected,
                  "all production notice text participates in measurement");
    const auto *bar = editor->verticalScrollBar();
    const int visibleLines = qMax(1, (editor->viewport()->height() - qCeil(2 * margin)) /
                                    qMax(1, editor->fontMetrics().lineSpacing()));
    audit.require(lines <= visibleLines + 1 ||
                  (editor->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff && bar->isEnabled() &&
                   bar->maximum() - bar->minimum() >= lines - visibleLines - 1),
                  "every release notice line is visible or reachable through native editor scrolling");
}

bool actionReachable(QWidget *root, const QString &name)
{
    auto *button = root->findChild<QAbstractButton *>(name);
    if (!button || !button->isEnabled()) return false;
    if (visible(button, root)) return true;
    for (auto *menu : root->findChildren<QMenu *>())
        for (auto *action : menu->actions())
            if (action->isVisible() && action->isEnabled() && action->text() == button->text()) return true;
    return false;
}

QString catalogText(Audit &audit, const char *source)
{
    const QString actual = UiLanguage::text(source);
    const QLocale locale;
    if (locale.name() == QStringLiteral("zh_CN")) {
        audit.require(actual == QString::fromUtf8(source), "Simplified Chinese uses source caption");
        return actual;
    }
    const QString language = locale.name() == QStringLiteral("zh_TW")
        ? QStringLiteral("zh_TW") : locale.name().section(QLatin1Char('_'), 0, 0);
    QTranslator catalog;
    const bool loaded = catalog.load(QStringLiteral(":/i18n/floatingball_%1.qm").arg(language));
    const QString entry = loaded ? catalog.translate("FloatingBallUi", source) : QString();
    // An intentional translation can share all glyphs with the source. Query
    // the real QM directly so source fallback cannot masquerade as that entry.
    audit.require(loaded && !entry.isEmpty() && actual == entry,
                  QStringLiteral("actual QM catalog contains update translation: %1").arg(QString::fromUtf8(source)));
    return actual;
}

void translated(Audit &audit, QWidget *root, const char *name, const char *source, const QString &argument = {})
{
    auto *label = root->findChild<QLabel *>(QLatin1String(name));
    QString expected = catalogText(audit, source);
    if (!argument.isNull()) expected = expected.arg(argument);
    audit.require(visible(label, root) && label->text() == expected && !expected.isEmpty(),
                  QStringLiteral("actual translated update label: %1").arg(QLatin1String(name)));
}

void translatedAction(Audit &audit, QWidget *root, const char *name, const char *source)
{
    auto *button = root->findChild<QAbstractButton *>(QLatin1String(name));
    const QString expected = catalogText(audit, source);
    audit.require(button && button->text() == expected && button->accessibleName() == expected,
                  QStringLiteral("translated update action matches its accessible name: %1").arg(QLatin1String(name)));
}

void criticalBanner(Audit &audit, QWidget *root, UpdateState state)
{
    auto *banner = root->findChild<QWidget *>(QStringLiteral("criticalUpdateBanner"));
    audit.require(visible(banner, root) == (state == UpdateState::Critical),
                  "critical banner state=" + updateStateName(state));
    if (state != UpdateState::Critical || !banner) return;
    translated(audit, banner, "criticalUpdateTitle", "安全与关键更新已发布，请尽快查看发布说明并更新。");
    control(audit, banner->findChild<QAbstractButton *>(QStringLiteral("criticalOpenReleasePage")),
            root, "critical release page action");
    translatedAction(audit, banner, "criticalOpenReleasePage", "打开发布页面");
    for (auto *button : banner->findChildren<QAbstractButton *>())
        audit.require(!visible(button, banner) ||
                      (!button->objectName().contains("ignore", Qt::CaseInsensitive) &&
                       !button->objectName().contains("dismiss", Qt::CaseInsensitive)),
                      "critical banner has no dismiss/ignore action");
}

void passive(Audit &audit)
{
    auto *checker = ReleaseUpdateChecker::instance();
    audit.require(checker->findChildren<QNetworkReply *>().isEmpty(),
                  "painting update UI creates no network request");
    for (auto *timer : checker->findChildren<QTimer *>())
        audit.require(!timer->isActive(), "painting update UI starts no checker timers");
}
}

QString updateStateName(UpdateState state)
{
    switch (state) {
    case UpdateState::Idle: return QStringLiteral("idle");
    case UpdateState::Current: return QStringLiteral("current");
    case UpdateState::Recommended: return QStringLiteral("recommended");
    case UpdateState::Critical: return QStringLiteral("critical");
    case UpdateState::Ignored: return QStringLiteral("ignored");
    }
    return {};
}

bool updateAvailable(UpdateState state)
{
    return state == UpdateState::Recommended || state == UpdateState::Critical;
}

void seedUpdate(Audit &audit, UpdateState state)
{
    auto *previous = ReleaseUpdateChecker::instance();
    const QString current = previous->currentVersion();
    audit.require(!current.isEmpty(), "compiled installed version supplied to production checker");
    const QString next = nextPatchTag(current);
    audit.require(!next.isEmpty() && ReleaseUpdate::newer(next.toStdString(), current.toStdString()),
                  "fixture next-patch release is newer than the compiled installed version");
    delete previous;
    settle();
    auto settings = preferences();
    settings.remove(QStringLiteral("updates"));
    if (state != UpdateState::Idle) {
        const std::string json = ReleaseUpdate::serialize(releaseFixture(state, current));
        audit.require(!json.empty(), "production serializer accepts the release fixture");
        settings.setValue(QStringLiteral("updates/cache"),
                          QByteArray(json.data(), static_cast<qsizetype>(json.size())));
    }
    settings.sync();
    audit.require(settings.status() == QSettings::NoError, "isolated update cache persisted");
    auto *checker = ReleaseUpdateChecker::instance();
    if (state != UpdateState::Idle)
        audit.require(checker->latest() && QString::fromStdString(checker->latest()->tag) ==
                      (state == UpdateState::Current ? current : next),
                      "production cache retains the expected dynamic release tag");
    audit.require(checker == ReleaseUpdateChecker::instance(), "one checker per application");
    audit.require(checker->autoCheckUpdates(), "automatic check defaults to enabled");
    checker->setAutoCheckUpdates(false);
    if (state == UpdateState::Ignored) checker->ignore();
    if (state == UpdateState::Critical) {
        checker->ignore();
        audit.require(!checker->ignored() && checker->critical(), "critical release cannot be ignored");
    }
    audit.require(checker->ignored() == (state == UpdateState::Ignored), "production ignored state");
    // An ignored release can remain available as data, but is excluded from notice surfaces.
    audit.require(checker->available() == (state != UpdateState::Idle && state != UpdateState::Current),
                  "production version comparison matches cached fixture");
    audit.require(checker->critical() == (state == UpdateState::Critical), "production critical state");
    const auto expectedStatus = state == UpdateState::Idle ? ReleaseUpdateChecker::Status::Idle :
        state == UpdateState::Current ? ReleaseUpdateChecker::Status::Current : ReleaseUpdateChecker::Status::Available;
    audit.require(checker->status() == expectedStatus, "production cached status");
    audit.require(checker->findChildren<QNetworkReply *>().isEmpty(), "cached fixtures issue no network requests");
    for (auto *timer : checker->findChildren<QTimer *>())
        audit.require(!timer->isActive(), "checker constructor schedules no background timers");
}

void auditUpdateCard(Audit &audit, QWidget *dialog, UpdateState state, bool routed)
{
    passive(audit);
    const auto cards = dialog->findChildren<QWidget *>(QStringLiteral("updateCard"));
    audit.require(cards.size() == 1, "one real Settings Update card constructed");
    QWidget *card = cards.value(0);
    audit.require(visible(card, dialog), "Update card remains present in every state");
    if (!card) return;
    translated(audit, card, "updateTitle", "关于与更新");
    translated(audit, card, "updateCurrentVersion", "当前版本：%1", ReleaseUpdateChecker::instance()->currentVersion());
#if defined(Q_OS_MACOS)
    const char *installHint = "请沿用原安装渠道：Homebrew cask 用户通过 Homebrew 更新；DMG 用户从发布页面下载新的 DMG。";
#elif defined(Q_OS_WIN)
    const char *installHint = "请沿用原安装渠道：ZIP 用户从发布页面下载新的 ZIP；软件包管理器用户通过原软件包管理器更新。";
#else
    const char *installHint = "请沿用原安装渠道：软件包管理器用户通过原软件包管理器更新；手动安装用户从发布页面下载新的 tarball。";
#endif
    translated(audit, card, "updateInstallHint", installHint);
    translated(audit, card, "updatePrivacyNote", "查询 GitHub Releases（keithxc/floatingball）；不发送遥测数据。");
    if (QLocale().language() == QLocale::English) {
        auto *privacy = card->findChild<QLabel *>(QStringLiteral("updatePrivacyNote"));
        audit.require(privacy && privacy->text() ==
                      QStringLiteral("Queries GitHub Releases (keithxc/floatingball); no telemetry is sent."),
                      "English privacy note preserves the required exact copy");
    }
    const char *status = state == UpdateState::Idle ? "尚未检查更新" :
        state == UpdateState::Current ? "已是最新版本" :
        state == UpdateState::Ignored ? "已忽略此版本的提醒" : "发现新版本";
    translated(audit, card, "updateStatus", status);
    auto *check = card->findChild<QAbstractButton *>(QStringLiteral("checkUpdateNow"));
    control(audit, check, dialog, "manual update check");
    translatedAction(audit, card, "checkUpdateNow", "立即检查");
    auto *automatic = card->findChild<QAbstractButton *>(QStringLiteral("autoCheckUpdates"));
    control(audit, automatic, dialog, "automatic update preference");
    translatedAction(audit, card, "autoCheckUpdates", "自动检查更新");
    audit.require(labelContains(card, ReleaseUpdateChecker::instance()->currentVersion()),
                  "installed version displayed in real Update card");
    const bool cached = state != UpdateState::Idle;
    translatedAction(audit, card, "openReleasePage", "打开发布页面");
    audit.require(actionReachable(card, "openReleasePage") == cached,
                  "release page action enabled and reachable exactly when a cached release exists");
    for (const char *name : {"updateLatestVersion", "updatePublishedDate", "updateNotice"})
        audit.require(visible(card->findChild<QWidget *>(QLatin1String(name)), card) == cached,
                      QStringLiteral("release section participation: %1").arg(QLatin1String(name)));
    audit.require(visible(card->findChild<QWidget *>("updateUrgency"), card) ==
                  (state != UpdateState::Idle && state != UpdateState::Current), "urgency section participation");
    if (cached) {
        notice(audit, card);
        const QString expectedTag = state == UpdateState::Current
            ? ReleaseUpdateChecker::instance()->currentVersion()
            : nextPatchTag(ReleaseUpdateChecker::instance()->currentVersion());
        translated(audit, card, "updateLatestVersion", "最新版本：%1", expectedTag);
    }
    audit.require(actionReachable(card, "ignoreUpdateVersion") == (state == UpdateState::Recommended),
                  "ignore action reachable only for a nonignored recommended release");
    audit.require(actionReachable(card, "restoreUpdateNotice") == (state == UpdateState::Ignored),
                  "restore notice action reachable only for an ignored release");
    if (state != UpdateState::Idle && state != UpdateState::Current)
        translated(audit, card, "updateUrgency", state == UpdateState::Critical ? "安全与关键更新" : "建议更新");
    criticalBanner(audit, dialog, state);
    if (state == UpdateState::Critical) {
        for (auto *button : card->findChildren<QAbstractButton *>()) {
            if (!visible(button, card)) continue;
            audit.require(!button->objectName().contains("ignore", Qt::CaseInsensitive) &&
                          button->text() != UiLanguage::text("忽略此版本") &&
                          button->text() != UiLanguage::text("忽略此更新"),
                          "critical Update card has no ignore action");
        }
    }
    // Viewport visibility is checked only after a real badge activation. General
    // geometry auditing inspects all scroll content without moving the scrollbars.
    if (routed) {
        QScrollArea *owner = nullptr;
        for (auto *area : dialog->findChildren<QScrollArea *>())
            if (area->widget() && area->widget()->isAncestorOf(card)) { owner = area; break; }
        audit.require(owner, "badge route enters the production Settings scroll content");
        if (owner) {
            const QRect rect(card->mapTo(owner->viewport(), QPoint()), card->size());
            audit.require(owner->viewport()->rect().intersects(rect),
                          "badge activation scrolls to the Update card");
            auto *heading = card->findChild<QLabel *>(QStringLiteral("updateTitle"));
            audit.require(heading && owner->viewport()->rect().contains(
                              QRect(heading->mapTo(owner->viewport(), QPoint()), heading->size())),
                          "badge route makes the complete Update heading visible in the Settings viewport");
            if (heading) {
                const QRect headingRect(heading->mapTo(owner->viewport(), QPoint()), heading->size());
                const int contentTop = heading->mapTo(owner->widget(), QPoint()).y();
                const auto *bar = owner->verticalScrollBar();
                // Derive the attainable landing position from content geometry,
                // never from the current scroll position (which may be wrong).
                const int landingTop = qMax(contentTop - bar->maximum(),
                                            qMin(8, contentTop - bar->minimum()));
                audit.require(qAbs(headingRect.top() - landingTop) <= 1,
                              QStringLiteral("badge route aligns heading: at %1, expected %2, viewport %3, scroll %4/%5")
                                  .arg(headingRect.top()).arg(landingTop).arg(owner->viewport()->height())
                                  .arg(bar->value()).arg(bar->maximum()));
                if (cached) {
                    auto *latest = card->findChild<QLabel *>(QStringLiteral("updateLatestVersion"));
                    audit.require(visible(latest, card), "routed cached release has a latest version label");
                    if (latest) {
                        const QRect latestRect(latest->mapTo(owner->viewport(), QPoint()), latest->size());
                        const int releaseSpan = latest->mapTo(owner->widget(), QPoint()).y()
                            + latest->height() - contentTop;
                        if (releaseSpan <= owner->viewport()->height() - landingTop)
                            audit.require(owner->viewport()->rect().contains(latestRect),
                                          "badge route shows the whole latest version label when it fits below the heading");
                    }
                }
            }
            if (card->mapTo(owner->widget(), QPoint()).y() > owner->viewport()->height())
                audit.require(owner->verticalScrollBar()->value() > owner->verticalScrollBar()->minimum(),
                              "badge route actually advances the Settings scrollbar");
        }
    }
}

void auditUpdateHome(Audit &audit, QWidget *home, UpdateState state)
{
    passive(audit);
    auto *badge = home->findChild<QAbstractButton *>(QStringLiteral("updateBadge"));
    audit.require(visible(badge, home) == updateAvailable(state), "update badge state=" + updateStateName(state));
    criticalBanner(audit, home, state);
    if (updateAvailable(state)) {
        control(audit, badge, home, "Control Center update badge");
        audit.require(badge && badge->accessibleName() == UiLanguage::text("查看软件更新"),
                      "symbol badge exposes its translated update action");
    }
}

void captureUpdate(Audit &audit, QWidget *surface, QWidget *target,
                   const QString &directory, const QString &name)
{
    audit.require(target && visible(target, surface), "capture target is real visible production content: " + name);
    if (!target) return;
    settle();
    // QWidget::grab renders the complete live widget, including a tall Settings
    // card whose text is reachable by scrolling. It does not crop to the viewport.
    const QPixmap pixmap = target->grab();
    audit.require(!pixmap.isNull() && pixmap.width() > 0 && pixmap.height() > 0,
                  "nonempty full production capture: " + name);
    audit.require(QDir().mkpath(directory) && pixmap.save(QDir(directory).filePath(name + ".png")),
                  "save production update evidence: " + name);
}
}
