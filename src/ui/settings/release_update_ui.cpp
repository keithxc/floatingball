#include "release_update_ui.h"
#include "release_update_checker.h"
#include "adaptive_ui.h"
#include "orbfacestudio.h"
#include "uilanguage.h"
#include <QAbstractTextDocumentLayout>
#include <QDateTime>
#include <QEvent>
#include <QFontMetricsF>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace ReleaseUpdateUi {
namespace {
bool darkSurface(const QWidget *widget)
{
    const auto *surface = widget->parentWidget() ? widget->parentWidget() : widget;
    return surface->palette().color(QPalette::Window).lightness() < 128;
}

// Keep the adaptive binding's width/minimum metrics, and supply the full native
// wrapped height (including fallback-font ink) to the containing box layout.
class WrapLabel final : public QLabel
{
public:
    explicit WrapLabel(QWidget *parent) : QLabel(parent) { setIndent(0); }
    int heightForWidth(int width) const override
    {
        const int native = QLabel::heightForWidth(width);
        if (!wordWrap() || text().isEmpty()) return native;
        const auto margins = contentsMargins();
        const int textWidth = width - margins.left() - margins.right() - 2 * margin();
        if (textWidth <= 0) return native;
        const QFontMetricsF fm(font(), this);
        QString value = text();
        value.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        value.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        value.replace(QLatin1Char('\n'), QChar::LineSeparator);
        QTextLayout lines(value, font(), this);
        QTextOption option;
        option.setWrapMode(QTextOption::WordWrap);
        option.setTextDirection(layoutDirection());
        lines.setTextOption(option);
        qreal bottom = -fm.leading(), inkTop = 0, inkBottom = 0;
        lines.beginLayout();
        while (true) {
            auto line = lines.createLine();
            if (!line.isValid()) break;
            line.setLineWidth(textWidth);
            line.setPosition(QPointF(0, std::ceil(bottom + fm.leading())));
            QString run = value.mid(line.textStart(), line.textLength());
            run.remove(QChar::LineSeparator);
            const QRectF ink = fm.tightBoundingRect(run);
            const qreal baseline = line.y() + line.ascent();
            inkTop = qMin(inkTop, baseline + qMin(-line.ascent(), ink.top()));
            inkBottom = qMax(inkBottom, baseline + qMax(line.descent(), ink.bottom()));
            bottom = baseline + line.descent();
        }
        lines.endLayout();
        const qreal bounds = fm.boundingRect(QRectF(0, 0, textWidth, QWIDGETSIZE_MAX),
                                             Qt::TextWordWrap, text()).height();
        return qMax(native, int(std::ceil(qMax(bounds, inkBottom - inkTop)))
            + margins.top() + margins.bottom() + 2 * margin());
    }
};

// Keep QLabel's native text and accessibility, but measure precisely the same
// content rectangle that it paints. No stylesheet frame or implicit indent.
class UrgencyLabel final : public QLabel
{
public:
    explicit UrgencyLabel(QWidget *parent) : QLabel(parent)
    {
        setObjectName(QStringLiteral("updateUrgency"));
        setTextFormat(Qt::PlainText);
        setIndent(0);
        setContentsMargins(10, 3, 10, 3);
        setAlignment(Qt::AlignCenter);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override
    {
        const QFontMetricsF fm(font(), this);
        const QRectF ink = fm.tightBoundingRect(text());
        const qreal width = qMax(fm.horizontalAdvance(text()), ink.right()) - qMin(qreal(0), ink.left());
        const qreal height = qMax(qMax(fm.ascent(), -ink.top()) + qMax(fm.descent(), ink.bottom()),
                                  fm.boundingRect(QRectF(), Qt::TextSingleLine, text()).height());
        return QSize(int(std::ceil(width)) + 22, int(std::ceil(height)) + 10);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
    void setCritical(bool critical)
    {
        m_critical = critical;
        const bool dark = darkSurface(this);
        QPalette colors = palette();
        colors.setColor(QPalette::WindowText, m_critical ? QColor(dark ? "#ffd9de" : "#842336")
                                                       : QColor(dark ? "#e1e9f2" : "#34465a"));
        if (colors != palette()) setPalette(colors);
        update();
    }
protected:
    void paintEvent(QPaintEvent *event) override
    {
        const bool dark = darkSurface(this);
        const QColor background = m_critical ? QColor(dark ? "#40262a" : "#fff0f1")
                                              : QColor(dark ? "#29323b" : "#eef2f6");
        const QColor border = m_critical ? QColor(dark ? "#a36872" : "#d8a0a9")
                                          : QColor(dark ? "#677788" : "#9daaba");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(border);
        painter.setBrush(background);
        const QRectF area = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
        painter.drawRoundedRect(area, area.height() / 2, area.height() / 2);
        painter.end();
        QLabel::paintEvent(event);
    }
private:
    bool m_critical = false;
};

class NoticeEdit final : public QPlainTextEdit
{
public:
    explicit NoticeEdit(QWidget *parent) : QPlainTextEdit(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setStyleSheet(QStringLiteral("QPlainTextEdit#updateNotice { background:transparent; border:1px solid transparent; border-radius:4px; }"
                                    "QPlainTextEdit#updateNotice:focus { border-color:palette(highlight); }"));
        connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, [this] { scheduleFit(); });
        connect(this, &QPlainTextEdit::textChanged, this, [this] { scheduleFit(); });
        scheduleFit();
    }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QPlainTextEdit::resizeEvent(event);
        scheduleFit();
    }
    void changeEvent(QEvent *event) override
    {
        QPlainTextEdit::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) scheduleFit();
    }
private:
    void scheduleFit()
    {
        if (m_pending) return;
        m_pending = true;
        QTimer::singleShot(0, this, [this] {
            m_pending = false;
            qreal used = 0;
            int count = 0;
            // Force native block layout only until the bounded five-line view
            // is full. Longer untrusted notes retain native keyboard scrolling.
            for (auto block = document()->begin(); block.isValid() && count < 5; block = block.next()) {
                document()->documentLayout()->blockBoundingRect(block);
                auto *lines = block.layout();
                for (int i = 0; i < lines->lineCount() && count < 5; ++i, ++count)
                    used += lines->lineAt(i).height();
            }
            const qreal content = qMax(used, qreal(fontMetrics().lineSpacing() * 2));
            const int chrome = qMax(2, height() - viewport()->height());
            const int wanted = int(std::ceil(content + 2 * document()->documentMargin())) + chrome;
            if (height() != wanted || minimumHeight() != wanted) setFixedHeight(wanted);
        });
    }
    bool m_pending = false;
};

QString installHint()
{
#if defined(Q_OS_MACOS)
    return UiLanguage::text("请沿用原安装渠道：Homebrew cask 用户通过 Homebrew 更新；DMG 用户从发布页面下载新的 DMG。");
#elif defined(Q_OS_WIN)
    return UiLanguage::text("请沿用原安装渠道：ZIP 用户从发布页面下载新的 ZIP；软件包管理器用户通过原软件包管理器更新。");
#else
    return UiLanguage::text("请沿用原安装渠道：软件包管理器用户通过原软件包管理器更新；手动安装用户从发布页面下载新的 tarball。");
#endif
}

QLabel *label(QWidget *parent, const char *name, bool wrap = true)
{
    QLabel *result = wrap ? new WrapLabel(parent) : new QLabel(parent);
    result->setObjectName(QLatin1String(name));
    result->setTextFormat(Qt::PlainText);
    if (wrap) AdaptiveUi::configureWrapLabel(result);
    return result;
}

QString urgencyText(ReleaseUpdate::Urgency urgency)
{
    switch (urgency) {
    case ReleaseUpdate::Urgency::Critical: return UiLanguage::text("安全与关键更新");
    case ReleaseUpdate::Urgency::Recommended: return UiLanguage::text("建议更新");
    default: return UiLanguage::text("可选更新");
    }
}

QString statusText(ReleaseUpdateChecker *checker)
{
    using Status = ReleaseUpdateChecker::Status;
    switch (checker->status()) {
    case Status::Checking: return UiLanguage::text("正在检查更新…");
    case Status::Current: return UiLanguage::text("已是最新版本");
    case Status::Available:
        return checker->ignored() ? UiLanguage::text("已忽略此版本的提醒")
                                  : UiLanguage::text("发现新版本");
    case Status::Error: return UiLanguage::text("检查失败，请稍后重试。已有的发布信息仍可查看。");
    default: return UiLanguage::text("尚未检查更新");
    }
}

QPushButton *button(QWidget *parent, const char *name)
{
    auto *result = new QPushButton(parent);
    result->setObjectName(QLatin1String(name));
    result->setAutoDefault(false);
    return result;
}
} // namespace

UpdateCard::UpdateCard(QWidget *parent, ReleaseUpdateChecker *checker)
    : QWidget(parent), m_checker(checker ? checker : ReleaseUpdateChecker::instance())
{
    setObjectName(QStringLiteral("updateCard"));
    setMinimumWidth(0);
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(6, 8, 6, 8);
    column->setSpacing(8);
    m_title = label(this, "updateTitle");
    m_title->setFocusPolicy(Qt::StrongFocus);
    QFont titleFont;
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_current = label(this, "updateCurrentVersion");
    m_latest = label(this, "updateLatestVersion");
    m_status = label(this, "updateStatus");
    m_urgency = new UrgencyLabel(this);
    m_date = label(this, "updatePublishedDate");
    for (auto *item : {m_title, m_current, m_latest, m_status}) column->addWidget(item);
    column->addWidget(m_urgency, 0, Qt::AlignLeading);
    column->addWidget(m_date);

    // Release notes are untrusted plain text. Native word-or-anywhere wrapping
    // and a bounded, keyboard-scrollable viewport also handle very long tokens.
    m_notice = new NoticeEdit(this);
    m_notice->setObjectName(QStringLiteral("updateNotice"));
    m_notice->setReadOnly(true);
    m_notice->setTabChangesFocus(true);
    m_notice->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_notice->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_notice->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_notice->setMinimumWidth(0);
    column->addWidget(m_notice);
    m_hint = label(this, "updateInstallHint");
    m_privacy = label(this, "updatePrivacyNote");
    column->addWidget(m_hint);
    column->addWidget(m_privacy);
    m_auto = new OrbSettingsCheckBox({}, this);
    m_auto->setObjectName(QStringLiteral("autoCheckUpdates"));
    m_auto->setChecked(m_checker->autoCheckUpdates());
    column->addWidget(m_auto);

    m_actions = new AdaptiveUi::AdaptiveOverflowBar(this, UiLanguage::text("更多操作"));
    m_actions->setObjectName(QStringLiteral("updateActions"));
    m_check = button(m_actions, "checkUpdateNow");
    m_open = button(m_actions, "openReleasePage");
    m_ignore = button(m_actions, "ignoreUpdateVersion");
    m_restore = button(m_actions, "restoreUpdateNotice");
    m_actions->addButton(m_check, 20);
    m_actions->addButton(m_open, 10);
    m_actions->addButton(m_ignore);
    m_actions->addButton(m_restore);
    column->addWidget(m_actions);
    connect(m_check, &QPushButton::clicked, m_checker, &ReleaseUpdateChecker::checkNow);
    connect(m_open, &QPushButton::clicked, m_checker, &ReleaseUpdateChecker::openReleasePage);
    connect(m_ignore, &QPushButton::clicked, m_checker, &ReleaseUpdateChecker::ignore);
    connect(m_restore, &QPushButton::clicked, m_checker, &ReleaseUpdateChecker::restore);
    connect(m_checker, &ReleaseUpdateChecker::changed, this, &UpdateCard::refresh);
    m_ready = true;
    refresh();
}

void UpdateCard::refresh()
{
    m_title->setText(UiLanguage::text("关于与更新"));
    setAccessibleName(m_title->text());
    setAccessibleDescription(m_title->text());
    m_title->setAccessibleName(m_title->text());
    m_title->setAccessibleDescription(m_title->text());
    AdaptiveUi::configureElidedDataLabel(m_current,
        UiLanguage::text("当前版本：%1").arg(m_checker->currentVersion()));
    m_status->setText(statusText(m_checker));
    m_hint->setText(installHint());
    m_privacy->setText(UiLanguage::text("查询 GitHub Releases（keithxc/floatingball）；不发送遥测数据。"));
    m_auto->setText(UiLanguage::text("自动检查更新"));
    m_auto->setAccessibleName(m_auto->text());
    m_auto->setToolTip(UiLanguage::text("保存设置后生效；取消会保留原来的选择。"));
    m_auto->setAccessibleDescription(m_auto->toolTip());
    m_auto->setMinimumHeight(AdaptiveUi::minControlHeight(m_auto->font()));
    m_check->setText(UiLanguage::text("立即检查"));
    m_open->setText(UiLanguage::text("打开发布页面"));
    m_ignore->setText(UiLanguage::text("忽略此版本"));
    m_restore->setText(UiLanguage::text("恢复提醒"));
    for (auto *item : {m_check, m_open, m_ignore, m_restore}) {
        item->setAccessibleName(item->text());
        item->setAccessibleDescription(item->text());
        item->setToolTip(item->text());
        AdaptiveUi::fitButton(item);
    }
    m_check->setEnabled(m_checker->status() != ReleaseUpdateChecker::Status::Checking);
    m_notice->setAccessibleName(UiLanguage::text("更新说明"));
    m_notice->setAccessibleDescription(m_notice->accessibleName());
    QPalette noticeColors = m_notice->palette();
    noticeColors.setColor(QPalette::Text, darkSurface(this) ? QColor("#e1e9f2") : QColor("#23303f"));
    if (noticeColors != m_notice->palette()) m_notice->setPalette(noticeColors);

    const auto &release = m_checker->latest();
    const bool available = m_checker->available() && release.has_value();
    m_latest->setVisible(release.has_value());
    m_urgency->setVisible(available);
    m_date->setVisible(release.has_value());
    m_notice->setVisible(release.has_value());
    m_open->setEnabled(release && !ReleaseUpdate::safeUrl(release->url, release->tag).empty());
    // Even a stale ignored tag may never suppress a critical release.
    const bool dismissible = available && !m_checker->critical();
    m_actions->setButtonVisible(m_ignore, dismissible && !m_checker->ignored());
    m_actions->setButtonVisible(m_restore, dismissible && m_checker->ignored());
    if (!release) return;
    AdaptiveUi::configureElidedDataLabel(m_latest,
        UiLanguage::text("最新版本：%1").arg(QString::fromStdString(release->tag)));
    m_urgency->setText(urgencyText(release->urgency));
    m_urgency->setAccessibleName(m_urgency->text());
    m_urgency->setAccessibleDescription(m_urgency->text());
    static_cast<UrgencyLabel *>(m_urgency)->setCritical(release->urgency == ReleaseUpdate::Urgency::Critical);
    const auto date = QDateTime::fromString(QString::fromStdString(release->publishedAt), Qt::ISODate);
    m_date->setVisible(date.isValid());
    if (date.isValid())
        m_date->setText(UiLanguage::text("发布日期：%1").arg(QLocale().toString(date.toLocalTime().date(), QLocale::ShortFormat)));
    const QString notice = QString::fromStdString(ReleaseUpdate::resolveNotice(*release, QLocale().name().toStdString()));
    const QString text = notice.isEmpty() ? UiLanguage::text("暂无更新说明，请查看发布页面。") : notice;
    if (m_notice->toPlainText() != text) m_notice->setPlainText(text);
}

void UpdateCard::focusHeading()
{
    m_title->setFocus(Qt::OtherFocusReason);
    // Align the heading near the top so release details are visible too. The
    // scrollbar naturally clamps when there is too little content below it.
    for (QWidget *owner = parentWidget(); owner; owner = owner->parentWidget()) {
        if (auto *scroll = qobject_cast<QScrollArea *>(owner)) {
            auto *bar = scroll->verticalScrollBar();
            const auto align = [this, scroll, bar] {
                bar->setValue(m_title->mapTo(scroll->widget(), QPoint()).y() - 8);
            };
            align();
            // The notice may finish wrapping after the first scroll. Follow the
            // opening layout's range adjustment only while the view stays here.
            auto *opening = new QObject(this);
            connect(bar, &QScrollBar::rangeChanged, opening,
                    [bar, landing = bar->value(), align](int, int) mutable {
                if (bar->value() != landing || bar->isSliderDown()) return;
                align();
                landing = bar->value();
            });
            QTimer::singleShot(0, opening, [opening] { opening->deleteLater(); });
            break;
        }
    }
}

bool UpdateCard::event(QEvent *event)
{
    const bool handled = QWidget::event(event);
    if (m_ready && (event->type() == QEvent::Resize || event->type() == QEvent::Show
        || event->type() == QEvent::LayoutRequest || event->type() == QEvent::FontChange
        || event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::StyleChange
        || event->type() == QEvent::LanguageChange || event->type() == QEvent::LayoutDirectionChange
        || event->type() == QEvent::ScreenChangeInternal || event->type() == QEvent::DevicePixelRatioChange)) {
        // QVBoxLayout may compress wrapped children down to their single-line
        // minima. Reserve the current-width total instead, also after NoticeEdit
        // changes height asynchronously. Recompute from scratch so widening shrinks.
        const int wanted = layout()->totalHeightForWidth(width());
        if (wanted >= 0 && minimumHeight() != wanted) setMinimumHeight(wanted);
    }
    return handled;
}

void UpdateCard::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (!m_ready) return;
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange
        || event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::StyleChange) refresh();
}

CriticalBanner::CriticalBanner(QWidget *parent, ReleaseUpdateChecker *checker)
    : QWidget(parent), m_checker(checker ? checker : ReleaseUpdateChecker::instance())
{
    setObjectName(QStringLiteral("criticalUpdateBanner"));
    setMinimumWidth(0);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    setAttribute(Qt::WA_StyledBackground, true);
    auto *column = new QVBoxLayout(this);
    column->setContentsMargins(10, 8, 10, 8);
    column->setSpacing(4);
    m_title = label(this, "criticalUpdateTitle");
    m_open = button(this, "criticalOpenReleasePage");
    column->addWidget(m_title);
    column->addWidget(m_open, 0, Qt::AlignLeading);
    connect(m_open, &QPushButton::clicked, m_checker, &ReleaseUpdateChecker::openReleasePage);
    connect(m_checker, &ReleaseUpdateChecker::changed, this, &CriticalBanner::refresh);
    m_ready = true;
    refresh();
}

void CriticalBanner::refresh()
{
    const bool dark = darkSurface(this);
    const QString sheet = QStringLiteral(
        "QWidget#criticalUpdateBanner { background:%1; border:1px solid %2; border-radius:8px; }"
        "QLabel#criticalUpdateTitle { color:%3; background:transparent; }"
        "QPushButton#criticalOpenReleasePage { color:%3; background:%4; border:1px solid %2; border-radius:5px; padding:4px 10px; }"
        "QPushButton#criticalOpenReleasePage:hover { background:%1; }"
        "QPushButton#criticalOpenReleasePage:focus { border:2px solid %3; padding:3px 9px; }")
        .arg(dark ? "#35262a" : "#fff0f1", dark ? "#a36872" : "#d8a0a9",
             dark ? "#ffd9de" : "#842336", dark ? "#4a3238" : "#ffffff");
    if (styleSheet() != sheet) setStyleSheet(sheet);
    m_title->setText(UiLanguage::text("安全与关键更新已发布，请尽快查看发布说明并更新。"));
    setAccessibleName(urgencyText(ReleaseUpdate::Urgency::Critical));
    setAccessibleDescription(m_title->text());
    m_open->setText(UiLanguage::text("打开发布页面"));
    m_open->setAccessibleName(m_open->text());
    m_open->setAccessibleDescription(m_title->text());
    m_open->setToolTip(m_open->text());
    AdaptiveUi::fitButton(m_open);
    const auto &release = m_checker->latest();
    m_open->setEnabled(release && !ReleaseUpdate::safeUrl(release->url, release->tag).empty());
    setVisible(m_checker->critical());
}

void CriticalBanner::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (!m_ready) return;
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::StyleChange) refresh();
}

Badge::Badge(AdaptiveUi::AdaptiveOverflowBar *bar, ReleaseUpdateChecker *checker)
    : QToolButton(bar), m_bar(bar), m_checker(checker ? checker : ReleaseUpdateChecker::instance()),
      m_baseBarMinimumWidth(bar->minimumWidth())
{
    setObjectName(QStringLiteral("updateBadge"));
    setToolButtonStyle(Qt::ToolButtonIconOnly);
    setIconSize(QSize(16, 16));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    m_bar->addButton(this, 30);
    connect(m_checker, &ReleaseUpdateChecker::changed, this, &Badge::refresh);
    m_ready = true;
    refresh();
}

void Badge::refresh()
{
    const QString caption = UiLanguage::text("查看软件更新");
    setText(caption); // The overflow menu uses the full localized action name.
    setIcon(style()->standardIcon(QStyle::SP_ArrowUp));
    setAccessibleName(caption);
    setAccessibleDescription(caption);
    setToolTip(caption);
    AdaptiveUi::fitButton(this);
    const auto status = m_checker->status();
    const bool available = m_checker->available() && (!m_checker->ignored() || m_checker->critical())
        && status != ReleaseUpdateChecker::Status::Idle && status != ReleaseUpdateChecker::Status::Current;
    // Reserve room for this compact icon and the overflow trigger. Other header
    // actions can move into the menu without hiding the update affordance.
    m_bar->setMinimumWidth(available ? qMax(m_baseBarMinimumWidth,
        m_bar->minimumSizeHint().width() + sizeHint().expandedTo(minimumSize()).width() + 6)
        : m_baseBarMinimumWidth);
    m_bar->setButtonVisible(this, available);
}

void Badge::changeEvent(QEvent *event)
{
    QToolButton::changeEvent(event);
    if (!m_ready) return;
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange
        || event->type() == QEvent::StyleChange || event->type() == QEvent::DevicePixelRatioChange) refresh();
}
} // namespace ReleaseUpdateUi
