#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "release_update_ui.h"
#include "floatingwindow.h"
#include "systemstatus.h"
#include "uiicons.h"
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

using namespace SystemPopoverUi;

namespace {
class PopoverDragHeader final : public QWidget
{
public:
    using QWidget::QWidget;
protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            m_offset = e->globalPosition().toPoint() - window()->pos();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            window()->move(e->globalPosition().toPoint() - m_offset);
    }
private:
    QPoint m_offset;
};

// Keeps Home header compact ([powerPill] ... [utilities][close]) with zero dead gap,
// and keeps subpage header single-row ([back]  Title  [refresh][close]) whenever
// the localized title fits, dropping the title to a full-width second row only when needed.
class AdaptiveHeaderLayout final : public QLayout
{
public:
    AdaptiveHeaderLayout(QWidget *parent,
                         QWidget *backBtn,
                         QWidget *powerPill,
                         QWidget *utilities,
                         QWidget *refreshBtn,
                         QWidget *closeBtn,
                         QLabel *titleLbl)
        : QLayout(parent)
        , m_backBtn(backBtn)
        , m_powerPill(powerPill)
        , m_utilities(utilities)
        , m_refreshBtn(refreshBtn)
        , m_closeBtn(closeBtn)
        , m_titleLbl(titleLbl)
    {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(4);
        for (QWidget *w : {backBtn, powerPill, utilities, refreshBtn, closeBtn, static_cast<QWidget *>(titleLbl)}) {
            if (w) addWidget(w);
        }
    }
    ~AdaptiveHeaderLayout() override { while (auto *item = takeAt(0)) delete item; }
    void addItem(QLayoutItem *item) override { m_items.append(item); invalidate(); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int i) const override { return m_items.value(i); }
    QLayoutItem *takeAt(int i) override
    {
        if (i < 0 || i >= count()) return nullptr;
        auto *item = m_items.takeAt(i);
        invalidate();
        return item;
    }
    QSize minimumSize() const override
    {
        int h = 32;
        for (auto *item : m_items) {
            if (auto *w = item->widget(); w && !w->isHidden())
                h = qMax(h, item->minimumSize().height());
        }
        return QSize(0, h);
    }
    QSize sizeHint() const override
    {
        const int gap = qMax(0, spacing());
        const QSize closeSz = shown(m_closeBtn) ? pref(m_closeBtn) : QSize();
        int w = 346;
        if (shown(m_powerPill)) {
            const QSize pillSz = pref(m_powerPill);
            const bool hasUtil = shown(m_utilities);
            const QSize utilPref = hasUtil ? pref(m_utilities) : QSize();
            const int need = pillSz.width()
                + (hasUtil ? gap + utilPref.width() : 0)
                + (closeSz.width() > 0 ? gap + closeSz.width() : 0);
            w = qMax(w, need);
        }
        return QSize(w, heightForWidth(w));
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, qMax(0, width), 0), false); }
    void setGeometry(const QRect &rect) override { QLayout::setGeometry(rect); arrange(rect, true); }

private:
    static bool shown(const QWidget *w) { return w && !w->isHidden(); }
    static QSize pref(const QWidget *w)
    {
        if (!w) return {};
        return w->sizeHint().expandedTo(w->minimumSizeHint()).expandedTo(w->minimumSize());
    }

    int arrange(const QRect &rect, bool apply) const
    {
        const int width = qMax(0, rect.width());
        const int gap = qMax(0, spacing());
        const Qt::LayoutDirection dir = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
        const bool isHome = shown(m_powerPill);

        const QSize closeSz = shown(m_closeBtn) ? pref(m_closeBtn) : QSize();
        int row1H = qMax(32, closeSz.height());

        if (isHome) {
            const QSize pillSz = pref(m_powerPill);
            const bool hasUtil = shown(m_utilities);
            const QSize utilPref = hasUtil ? pref(m_utilities) : QSize();
            const int utilMinW = hasUtil ? m_utilities->minimumSizeHint().expandedTo(m_utilities->minimumSize()).width() : 0;

            const int closeW = closeSz.width();
            const int rightGap = (hasUtil && closeW > 0) ? gap : 0;
            const int minRightW = closeW + rightGap + utilMinW;
            const int rightRowH = qMax(32, qMax(closeSz.height(), utilPref.height()));
            const bool singleRow = (pillSz.width() + (minRightW > 0 ? gap + minRightW : 0) <= width);

            if (singleRow) {
                row1H = qMax(rightRowH, pillSz.height());
                int utilW = 0;
                if (hasUtil) {
                    const int budget = qMax(utilMinW, width - pillSz.width() - gap - closeW - rightGap);
                    utilW = qBound(utilMinW, utilPref.width(), budget);
                }
                const int pillW = pillSz.width();
                if (apply) {
                    const QRect rowRect(rect.x(), rect.y(), width, row1H);
                    auto place = [&](QWidget *w, int x, int cw, int ch) {
                        const int cy = rect.y() + (row1H - ch) / 2;
                        w->setGeometry(QStyle::visualRect(dir, rowRect, QRect(rect.x() + x, cy, cw, ch)));
                    };
                    place(m_powerPill, 0, pillW, pillSz.height());
                    if (closeW > 0) place(m_closeBtn, width - closeW, closeW, closeSz.height());
                    if (hasUtil) place(m_utilities, width - closeW - rightGap - utilW, utilW, utilPref.height());
                }
                return row1H;
            }

            // Narrow/large-font fallback: place utility & close controls on row 1,
            // and give powerPill its own clean full-width row 2 with zero overlap.
            const int utilW = hasUtil ? qBound(utilMinW, utilPref.width(), qMax(utilMinW, width - closeW - rightGap)) : 0;
            const int pillW = qMin(width, pillSz.width());
            if (apply) {
                const QRect row1Rect(rect.x(), rect.y(), width, rightRowH);
                auto place1 = [&](QWidget *w, int x, int cw, int ch) {
                    const int cy = rect.y() + (rightRowH - ch) / 2;
                    w->setGeometry(QStyle::visualRect(dir, row1Rect, QRect(rect.x() + x, cy, cw, ch)));
                };
                if (closeW > 0) place1(m_closeBtn, width - closeW, closeW, closeSz.height());
                if (hasUtil) place1(m_utilities, width - closeW - rightGap - utilW, utilW, utilPref.height());
                const QRect row2Rect(rect.x(), rect.y() + rightRowH + 6, width, pillSz.height());
                m_powerPill->setGeometry(QStyle::visualRect(dir, row2Rect,
                    QRect(rect.x(), rect.y() + rightRowH + 6, pillW, pillSz.height())));
            }
            return rightRowH + 6 + pillSz.height();
        }

        const QSize backSz = shown(m_backBtn) ? pref(m_backBtn) : QSize();
        const QSize refSz = shown(m_refreshBtn) ? pref(m_refreshBtn) : QSize();
        row1H = qMax(row1H, qMax(backSz.height(), refSz.height()));

        const int rightW = closeSz.width()
            + (refSz.width() > 0 ? refSz.width() + (closeSz.width() > 0 ? gap : 0) : 0);
        const int leftW = backSz.width();

        bool inlineTitle = false;
        int titleNeedW = 0;
        int titleInlineH = 0;
        int titleWrapH = 0;
        const bool hasTitle = shown(m_titleLbl);
        if (hasTitle) {
            const QFontMetricsF fm(m_titleLbl->font(), m_titleLbl);
            const auto margins = m_titleLbl->contentsMargins();
            const int hInset = margins.left() + margins.right() + 2 * m_titleLbl->margin() + 4;
            const int vInset = margins.top() + margins.bottom() + 2 * m_titleLbl->margin();
            const int singleLineW = qCeil(qMax(fm.horizontalAdvance(m_titleLbl->text()),
                                               fm.boundingRect(m_titleLbl->text()).width())) + hInset;
            titleNeedW = qMax(singleLineW, m_titleLbl->minimumSize().width());
            titleInlineH = qMax(qCeil(fm.height()) + vInset + 2, m_titleLbl->minimumSizeHint().height());
            const int availInline = width - leftW - rightW - 2 * (gap + 2);
            if (availInline >= titleNeedW) {
                inlineTitle = true;
                row1H = qMax(row1H, titleInlineH);
            } else {
                titleWrapH = qMax(m_titleLbl->minimumSizeHint().height(),
                                  m_titleLbl->hasHeightForWidth() ? m_titleLbl->heightForWidth(width) : titleInlineH);
            }
        }

        if (apply) {
            const QRect rowRect(rect.x(), rect.y(), width, row1H);
            auto place = [&](QWidget *w, int x, int cw, int ch) {
                const int cy = rect.y() + (row1H - ch) / 2;
                w->setGeometry(QStyle::visualRect(dir, rowRect, QRect(rect.x() + x, cy, cw, ch)));
            };
            if (shown(m_backBtn)) place(m_backBtn, 0, backSz.width(), backSz.height());
            int rightCursor = width;
            if (shown(m_closeBtn)) {
                rightCursor -= closeSz.width();
                place(m_closeBtn, rightCursor, closeSz.width(), closeSz.height());
                rightCursor -= gap;
            }
            if (shown(m_refreshBtn)) {
                rightCursor -= refSz.width();
                place(m_refreshBtn, rightCursor, refSz.width(), refSz.height());
            }
            if (hasTitle) {
                if (inlineTitle) {
                    const int slotLeft = leftW + gap + 2;
                    const int slotW = qMax(0, width - leftW - rightW - 2 * (gap + 2));
                    const int drawW = qMin(titleNeedW, slotW);
                    const int tx = slotLeft + (slotW - drawW) / 2;
                    place(m_titleLbl, tx, drawW, titleInlineH);
                } else {
                    const QRect titleRow(rect.x(), rect.y() + row1H + 4, width, titleWrapH);
                    m_titleLbl->setGeometry(QStyle::visualRect(dir, titleRow, titleRow));
                }
            }
        }
        return (hasTitle && !inlineTitle) ? (row1H + 4 + titleWrapH) : row1H;
    }

    QWidget *m_backBtn = nullptr;
    QWidget *m_powerPill = nullptr;
    QWidget *m_utilities = nullptr;
    QWidget *m_refreshBtn = nullptr;
    QWidget *m_closeBtn = nullptr;
    QLabel *m_titleLbl = nullptr;
    QList<QLayoutItem *> m_items;
};
} // namespace

void SystemPopover::initializeLayout()
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);

    auto *card = new QWidget(this);
    card->setObjectName(QStringLiteral("ccCard"));
    outer->addWidget(card);

    FloatingWindow::setPanelStyleSheet(
        card,
        "QWidget#ccCard { background:transparent; border:none; }"
        "QWidget#bentoGroup { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,22); border-radius:16px; }"
        "QLabel { color:#e2e8f0; background:transparent; }"
        "QLabel#ccTitle { color:#f5f8fd; font-weight:700; }"
        "QLabel#ccMeta { color:#cbd5e1; font-weight:600; }"
        "QLabel#ccSub { color:rgba(203,213,225,165); }"
        "QLabel#rowTitle { color:#f2f6fc; font-weight:600; }"
        "QLabel#rowSub, QLabel#tailscaleHomeSummary { color:rgba(196,206,220,165); }"
        "QLabel#sliderTag { color:rgba(203,213,225,180); font-weight:600; }"
        "QLabel#sliderVal { color:#f2f6fc; font-weight:600; }"
        "QToolButton { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,22); border-radius:10px; }"
        "QToolButton:hover { background:rgba(255,255,255,24); }"
        "QToolButton::menu-indicator { image:none; width:0px; }"
        "QMenu { background:rgba(24,30,42,248); color:#e2e8f0; border:1px solid rgba(255,255,255,30); padding:4px; }"
        "QMenu::item { padding:6px 12px; }"
        "QMenu::item:selected { background:rgba(56,152,255,125); }"
        "QToolButton#powerPill { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,24);"
        "                        border-radius:15px; padding:0 9px; font-weight:600; }"
        "QToolButton#powerPill:hover { background:rgba(255,255,255,22); }"
        "QToolButton#powerPill[accent=\"green\"] { background:rgba(110,219,160,24); border:1px solid rgba(110,219,160,92); color:#d1fae5; }"
        "QToolButton#powerPill[accent=\"blue\"]  { background:rgba(124,200,255,24); border:1px solid rgba(124,200,255,92); color:#dbeafe; }"
        "QToolButton#powerPill[accent=\"rose\"]  { background:rgba(255,82,114,28);  border:1px solid rgba(255,107,138,105); color:#ffe4e6; }"
        "QToolButton#hdrIconBtn { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,22); border-radius:15px; }"
        "QToolButton#hdrIconBtn:hover { background:rgba(255,255,255,24); border:1px solid rgba(255,255,255,46); }"
        "QToolButton#hdrIconBtn[unread=\"true\"] { background:rgba(255,77,109,46); color:#ffe4e6; border:1px solid rgba(255,107,138,150); }"
        "QToolButton#hdrIconBtn[unread=\"true\"]:hover { background:rgba(255,77,109,74); }"
        "QToolButton#updateBadge { background:rgba(56,152,255,34); color:#bae6fd; border:1px solid rgba(124,200,255,120); border-radius:15px; }"
        "QToolButton#updateBadge:hover { background:rgba(56,152,255,58); border-color:rgba(124,200,255,180); }"
        "QToolButton#hdrOrbSettingsBtn { background:rgba(56,189,248,22); color:#7dd3fc; border:1px solid rgba(125,211,252,78); border-radius:15px; }"
        "QToolButton#hdrOrbSettingsBtn:hover { background:rgba(56,189,248,46); border:1px solid rgba(125,211,252,145); }"
        "QToolButton#hdrDangerBtn { background:rgba(244,63,94,24); color:#fda4af; border:1px solid rgba(251,113,133,85); border-radius:15px; }"
        "QToolButton#hdrDangerBtn:hover { background:rgba(244,63,94,58); border:1px solid rgba(251,113,133,150); }"
        "QPushButton#notifBanner { background:rgba(255,77,109,28); border:1px solid rgba(255,112,140,105); border-radius:15px; text-align:left; }"
        "QPushButton#notifBanner:hover { background:rgba(255,77,109,44); }"
        "QPushButton#notifCardBtn { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,20); border-radius:14px; text-align:left; }"
        "QPushButton#notifCardBtn:hover { background:rgba(255,255,255,20); }"
        "QPushButton#notifCardBtn[unread=\"true\"] { background:rgba(255,77,109,22); border:1px solid rgba(255,112,140,98); }"
        "QPushButton#notifCardBtn[unread=\"true\"]:hover { background:rgba(255,77,109,38); }"
        "QToolButton#notifDismissBtn { background:rgba(255,255,255,10); color:#cbd5e1; border:1px solid rgba(255,255,255,18); border-radius:12px; }"
        "QToolButton#notifDismissBtn:hover { background:rgba(244,63,94,75); color:#ffffff; }"
        "QToolButton#backPill { background:rgba(255,255,255,12); color:#f2f6fc; border:1px solid rgba(255,255,255,24);"
        "                       border-radius:15px; padding:0 12px 0 8px; font-weight:600; }"
        "QToolButton#backPill:hover { background:rgba(255,255,255,24); }"
        "QPushButton#connRow { background:transparent; border:none; border-radius:11px; text-align:left; }"
        "QPushButton#connRow:hover { background:rgba(255,255,255,14); }"
        "QPushButton#connRow:pressed { background:rgba(255,255,255,24); }"
        "QPushButton#dndCard { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,22); border-radius:16px; text-align:left; }"
        "QPushButton#dndCard:hover { background:rgba(255,255,255,18); }"
        "QPushButton#dndCard[on=\"true\"] { background:rgba(139,92,246,48); border:1px solid rgba(167,139,250,140); }"
        "QToolButton#mediaBtn { background:rgba(255,255,255,12); border:1px solid rgba(255,255,255,22); border-radius:15px; }"
        "QToolButton#mediaBtn:hover { background:rgba(255,255,255,24); }"
        "QAbstractButton#tabBtn { background:rgba(255,255,255,12); color:#e2e8f0; border:1px solid rgba(255,255,255,20);"
        "                     border-radius:11px; padding:4px 10px; font-weight:600; }"
        "QAbstractButton#tabBtn:hover { background:rgba(255,255,255,24); color:#ffffff; }"
        "QAbstractButton#tabBtn[active=\"true\"] { background:rgba(56,152,255,125); color:#ffffff; border:1px solid rgba(124,200,255,175); }"
        "QToolButton#modeBtn { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,20);"
        "                      border-radius:12px; padding:5px 9px; font-weight:600; }"
        "QToolButton#modeBtn:hover { background:rgba(255,255,255,22); }"
        "QToolButton#modeBtn[active=\"true\"] { background:rgba(56,189,248,58); color:#ffffff; border:1px solid rgba(125,211,252,175); }"
        "QToolButton#modeBtn[tone=\"green\"][active=\"true\"] { background:rgba(16,185,129,60); color:#ffffff; border:1px solid rgba(52,211,153,175); }"
        "QToolButton#modeBtn[tone=\"blue\"][active=\"true\"]  { background:rgba(59,130,246,68); color:#ffffff; border:1px solid rgba(147,197,253,180); }"
        "QToolButton#modeBtn[tone=\"amber\"][active=\"true\"] { background:rgba(245,158,11,62); color:#ffffff; border:1px solid rgba(251,191,36,180); }"
        "QPushButton#rowBtn { background:rgba(255,255,255,10); color:#f2f6fc; border:1px solid rgba(255,255,255,18);"
        "                     border-radius:12px; padding:8px 11px; text-align:left; font-weight:500; }"
        "QPushButton#rowBtn:hover { background:rgba(255,255,255,20); }"
        "QPushButton#rowBtn[connected=\"true\"] { background:rgba(56,189,248,38); border:1px solid rgba(125,211,252,140); color:#ffffff; }"
        "QToolButton#footBtn { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,20);"
        "                      border-radius:12px; padding:7px 10px; font-weight:600; }"
        "QToolButton#footBtn:hover { background:rgba(255,255,255,22); color:#ffffff; }"
        "QToolButton#primaryBtn { background:rgba(56,152,255,128); color:#ffffff; border:1px solid rgba(124,200,255,175);"
        "                         border-radius:12px; padding:7px 12px; font-weight:600; }"
        "QToolButton#primaryBtn:hover { background:rgba(56,152,255,168); }"
        "QLineEdit#hsInput { background:rgba(12,16,24,145); color:#ffffff; border:1px solid rgba(255,255,255,26);"
        "                    border-radius:10px; padding:5px 9px; }"
        "QLineEdit#hsInput:focus { border:1px solid rgba(124,200,255,195); }");

    auto *root = new QVBoxLayout(card);
    root->setContentsMargins(9, 10, 9, 10);
    root->setSpacing(8);

    auto *header = new PopoverDragHeader(card);
    header->setObjectName(QStringLiteral("ccHeader"));
    header->setCursor(Qt::OpenHandCursor);

    m_backBtn = new QToolButton(header);
    m_backBtn->setObjectName(QStringLiteral("backPill"));
    m_backBtn->setIcon(FloatingIcons::make(FloatingIcons::ChevronLeft, QColor("#f2f6fc"), 15));
    m_backBtn->setIconSize(QSize(15, 15));
    m_backBtn->setText(UiLanguage::text("返回"));
    m_backBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    applyFontScale(m_backBtn, 0.94, QFont::DemiBold);
    m_backBtn->setMinimumHeight(qMax(32, AdaptiveUi::minControlHeight(m_backBtn->font(), 8)));
    AdaptiveUi::fitButton(m_backBtn);
    m_backBtn->setCursor(Qt::PointingHandCursor);
    m_backBtn->hide();
    connect(m_backBtn, &QToolButton::clicked, this, [this] { showPage(PageHome); });

    m_titleLbl = new QLabel(header);
    m_titleLbl->setObjectName(QStringLiteral("ccTitle"));
    applyFontScale(m_titleLbl, 1.10, QFont::Bold);
    AdaptiveUi::configureWrapLabel(m_titleLbl);
    QSizePolicy titlePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    titlePolicy.setHeightForWidth(true);
    m_titleLbl->setSizePolicy(titlePolicy);
    m_titleLbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_titleLbl->hide();

    initializePowerPill(header);

    m_headerUtilities = new AdaptiveUi::AdaptiveOverflowBar(header, UiLanguage::text("更多操作"));
    m_headerUtilities->setSpacing(3);
    m_headerUtilities->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto *updateBadge = new ReleaseUpdateUi::Badge(m_headerUtilities);
    const int hdrDim = qMax(32, AdaptiveUi::minControlHeight(font(), 8));
    updateBadge->setMinimumSize(hdrDim, hdrDim);
    AdaptiveUi::fitButton(updateBadge);
    connect(updateBadge, &QToolButton::clicked, this, [this] { hide(); emit updateSettingsRequested(); });

    m_hdrNotifBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Bell, QColor("#e2e8f0"), UiLanguage::text("通知中心"));
    connect(m_hdrNotifBtn, &QToolButton::clicked, this, [this] { showPage(PageNotifications); });
    m_headerUtilities->addButton(m_hdrNotifBtn, 15);
    m_hdrOrbSettingsBtn = makeHeaderButton(header, QStringLiteral("hdrOrbSettingsBtn"), FloatingIcons::Orb, QColor("#7dd3fc"), UiLanguage::text("悬浮球设置"));
    connect(m_hdrOrbSettingsBtn, &QToolButton::clicked, this, [this] { hide(); emit orbSettingsRequested(); });
    m_headerUtilities->addButton(m_hdrOrbSettingsBtn, 20);
    m_hdrSettingsBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Settings, QColor("#e2e8f0"), UiLanguage::text("系统设置"));
    connect(m_hdrSettingsBtn, &QToolButton::clicked, this, [this] { hide(); if (m_monitor) m_monitor->openKdeModule(QString()); });
    m_headerUtilities->addButton(m_hdrSettingsBtn, 10);
    initializeHeaderPowerButtons(header, m_headerUtilities);

    m_refreshBtn = new QToolButton(header);
    m_refreshBtn->setObjectName(QStringLiteral("hdrIconBtn"));
    m_refreshBtn->setText(QStringLiteral("↻"));
    m_refreshBtn->setToolTip(UiLanguage::text("刷新列表"));
    m_refreshBtn->setAccessibleName(UiLanguage::text("刷新列表"));
    m_refreshBtn->setMinimumSize(hdrDim, hdrDim);
    AdaptiveUi::fitButton(m_refreshBtn);
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    m_refreshBtn->hide();
    connect(m_refreshBtn, &QToolButton::clicked, this, [this] {
        if (m_currentPage == PageWifi) refreshWifi(true);
        else refreshCurrentPage();
    });

    m_closeBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Close, QColor("#cbd5e1"),
                                  UiLanguage::text("关闭控制中心"));
    m_closeBtn->setProperty("role", QStringLiteral("close"));
    m_closeBtn->setAccessibleName(UiLanguage::text("关闭控制中心"));
    connect(m_closeBtn, &QToolButton::clicked, this, &QWidget::hide);

    new AdaptiveHeaderLayout(header, m_backBtn, m_powerPill, m_headerUtilities,
                             m_refreshBtn, m_closeBtn, m_titleLbl);
    root->addWidget(header);
    root->addWidget(new ReleaseUpdateUi::CriticalBanner(card));

    // ---- Floating Overlay Action Status Pill (NEVER inserted into layout -> zero layout shift!) ----
    m_statusBanner = new QLabel(this);
    m_statusBanner->setObjectName(QStringLiteral("floatingStatusPill"));
    m_statusBanner->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_statusBanner->setAlignment(Qt::AlignCenter);
    AdaptiveUi::configureWrapLabel(m_statusBanner);
    m_statusBanner->hide();

    loadHotspotPrefs();

    // ---- Stacked Pages (Home through Tailscale, matching the public Page enum) ----
    m_stack = new QStackedWidget(card);
    m_stack->setMinimumSize(0, 0);
    m_stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto swipeHome = [this] { showPage(PageHome); };
    m_stack->addWidget(scrollablePage(buildHomePage(m_stack)));
    m_stack->addWidget(scrollablePage(buildWifiPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildHotspotPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildBluetoothPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildMihomoPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildCellularPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildNotificationsPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildDisplayPage(m_stack), swipeHome));
    m_stack->addWidget(scrollablePage(buildTailscalePage(m_stack), swipeHome));
    root->addWidget(m_stack, 1);
}
