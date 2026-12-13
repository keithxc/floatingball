#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "release_update_ui.h"
#include "floatingwindow.h"
#include "systemstatus.h"
#include "uiicons.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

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
        "QLabel#rowSub { color:rgba(196,206,220,165); }"
        "QLabel#sliderTag { color:rgba(203,213,225,180); font-weight:600; }"
        "QLabel#sliderVal { color:#f2f6fc; font-weight:600; }"
        "QToolButton { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,22); border-radius:10px; }"
        "QToolButton:hover { background:rgba(255,255,255,24); }"
        "QToolButton::menu-indicator { image:none; width:0px; }"
        "QMenu { background:rgba(24,30,42,248); color:#e2e8f0; border:1px solid rgba(255,255,255,30); padding:4px; }"
        "QMenu::item { padding:6px 12px; }"
        "QMenu::item:selected { background:rgba(56,152,255,125); }"
        "QToolButton#powerPill { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,24);"
        "                        border-radius:13px; padding:0 5px; font-weight:600; }"
        "QToolButton#powerPill:hover { background:rgba(255,255,255,22); }"
        "QToolButton#powerPill[accent=\"green\"] { background:rgba(110,219,160,24); border:1px solid rgba(110,219,160,92); color:#d1fae5; }"
        "QToolButton#powerPill[accent=\"blue\"]  { background:rgba(124,200,255,24); border:1px solid rgba(124,200,255,92); color:#dbeafe; }"
        "QToolButton#powerPill[accent=\"rose\"]  { background:rgba(255,82,114,28);  border:1px solid rgba(255,107,138,105); color:#ffe4e6; }"
        "QToolButton#hdrIconBtn { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,22); border-radius:13px; }"
        "QToolButton#hdrIconBtn:hover { background:rgba(255,255,255,24); border:1px solid rgba(255,255,255,44); }"
        "QToolButton#hdrIconBtn[unread=\"true\"] { background:rgba(255,77,109,46); color:#ffe4e6; border:1px solid rgba(255,107,138,150); }"
        "QToolButton#hdrIconBtn[unread=\"true\"]:hover { background:rgba(255,77,109,74); }"
        "QToolButton#hdrOrbSettingsBtn { background:rgba(124,200,255,22); color:#7dd3fc; border:1px solid rgba(124,200,255,72); border-radius:13px; }"
        "QToolButton#hdrOrbSettingsBtn:hover { background:rgba(124,200,255,44); border:1px solid rgba(124,200,255,140); }"
        "QToolButton#hdrDangerBtn { background:rgba(255,255,255,11); color:#fda4af; border:1px solid rgba(255,255,255,22); border-radius:13px; }"
        "QToolButton#hdrDangerBtn:hover { background:rgba(244,63,94,52); border:1px solid rgba(251,113,133,125); }"
        "QPushButton#notifBanner { background:rgba(255,77,109,28); border:1px solid rgba(255,112,140,105); border-radius:15px; text-align:left; }"
        "QPushButton#notifBanner:hover { background:rgba(255,77,109,44); }"
        "QPushButton#notifCardBtn { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,20); border-radius:14px; text-align:left; }"
        "QPushButton#notifCardBtn:hover { background:rgba(255,255,255,20); }"
        "QPushButton#notifCardBtn[unread=\"true\"] { background:rgba(255,77,109,22); border:1px solid rgba(255,112,140,98); }"
        "QPushButton#notifCardBtn[unread=\"true\"]:hover { background:rgba(255,77,109,38); }"
        "QToolButton#notifDismissBtn { background:rgba(255,255,255,10); color:#cbd5e1; border:1px solid rgba(255,255,255,18); border-radius:12px; }"
        "QToolButton#notifDismissBtn:hover { background:rgba(244,63,94,75); color:#ffffff; }"
        "QToolButton#backPill { background:rgba(255,255,255,12); color:#f2f6fc; border:1px solid rgba(255,255,255,24);"
        "                       border-radius:13px; padding:0 11px 0 7px; font-weight:600; }"
        "QToolButton#backPill:hover { background:rgba(255,255,255,24); }"
        "QPushButton#connRow { background:transparent; border:none; border-radius:11px; text-align:left; }"
        "QPushButton#connRow:hover { background:rgba(255,255,255,14); }"
        "QPushButton#connRow:pressed { background:rgba(255,255,255,24); }"
        "QPushButton#dndCard { background:rgba(255,255,255,10); border:1px solid rgba(255,255,255,22); border-radius:16px; text-align:left; }"
        "QPushButton#dndCard:hover { background:rgba(255,255,255,18); }"
        "QPushButton#dndCard[on=\"true\"] { background:rgba(139,92,246,48); border:1px solid rgba(167,139,250,140); }"
        "QToolButton#mediaBtn { background:rgba(255,255,255,12); border:1px solid rgba(255,255,255,22); border-radius:14px; }"
        "QToolButton#mediaBtn:hover { background:rgba(255,255,255,24); }"
        "QAbstractButton#tabBtn { background:rgba(255,255,255,12); color:#e2e8f0; border:1px solid rgba(255,255,255,20);"
        "                     border-radius:11px; padding:4px 9px; font-weight:600; }"
        "QAbstractButton#tabBtn:hover { background:rgba(255,255,255,24); color:#ffffff; }"
        "QAbstractButton#tabBtn[active=\"true\"] { background:rgba(56,152,255,125); color:#ffffff; border:1px solid rgba(124,200,255,175); }"
        "QToolButton#modeBtn { background:rgba(255,255,255,11); color:#e2e8f0; border:1px solid rgba(255,255,255,20);"
        "                      border-radius:12px; padding:6px 6px; font-weight:600; }"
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
    root->setContentsMargins(5, 11, 5, 11);
    root->setSpacing(8);

    auto *header = new PopoverDragHeader(card);
    header->setCursor(Qt::OpenHandCursor);
    auto *hdrLayout = new QVBoxLayout(header);
    hdrLayout->setContentsMargins(0, 0, 0, 0);
    hdrLayout->setSpacing(4);
    auto *hdrRow = new QHBoxLayout;
    hdrRow->setContentsMargins(0, 0, 0, 0);
    hdrRow->setSpacing(2);
    hdrLayout->addLayout(hdrRow);

    m_backBtn = new QToolButton(header);
    m_backBtn->setObjectName(QStringLiteral("backPill"));
    m_backBtn->setIcon(FloatingIcons::make(FloatingIcons::ChevronLeft, QColor("#f2f6fc"), 14));
    m_backBtn->setIconSize(QSize(14, 14));
    m_backBtn->setText(UiLanguage::text("返回"));
    m_backBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_backBtn->setMinimumHeight(26);
    AdaptiveUi::fitButton(m_backBtn);
    m_backBtn->setCursor(Qt::PointingHandCursor);
    m_backBtn->hide();
    connect(m_backBtn, &QToolButton::clicked, this, [this] { showPage(PageHome); });
    hdrRow->addWidget(m_backBtn, 1, Qt::AlignLeft);

    m_titleLbl = new QLabel(header);
    m_titleLbl->setObjectName(QStringLiteral("ccTitle"));
    AdaptiveUi::configureWrapLabel(m_titleLbl);
    QSizePolicy titlePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    titlePolicy.setHeightForWidth(true);
    m_titleLbl->setSizePolicy(titlePolicy);
    m_titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_titleLbl->hide();
    hdrLayout->addWidget(m_titleLbl);

    initializePowerPill(header);
    hdrRow->addWidget(m_powerPill, 2);

    m_headerUtilities = new AdaptiveUi::AdaptiveOverflowBar(header, UiLanguage::text("更多操作"));
    hdrRow->addWidget(m_headerUtilities, 1);
    auto *updateBadge = new ReleaseUpdateUi::Badge(m_headerUtilities);
    connect(updateBadge, &QToolButton::clicked, this, [this] { hide(); emit updateSettingsRequested(); });

    m_hdrNotifBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Bell, QColor("#e2e8f0"), UiLanguage::text("通知中心"));
    connect(m_hdrNotifBtn, &QToolButton::clicked, this, [this] { showPage(PageNotifications); });
    m_headerUtilities->addButton(m_hdrNotifBtn, 10);
    m_hdrOrbSettingsBtn = makeHeaderButton(header, QStringLiteral("hdrOrbSettingsBtn"), FloatingIcons::Orb, QColor("#7dd3fc"), UiLanguage::text("悬浮球设置"));
    connect(m_hdrOrbSettingsBtn, &QToolButton::clicked, this, [this] { hide(); emit orbSettingsRequested(); });
    m_headerUtilities->addButton(m_hdrOrbSettingsBtn, 20);
    m_hdrSettingsBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Settings, QColor("#e2e8f0"), UiLanguage::text("系统设置"));
    connect(m_hdrSettingsBtn, &QToolButton::clicked, this, [this] { hide(); if (m_monitor) m_monitor->openKdeModule(QString()); });
    m_headerUtilities->addButton(m_hdrSettingsBtn);
    initializeHeaderPowerButtons(header, m_headerUtilities);

    m_refreshBtn = new QToolButton(header);
    m_refreshBtn->setObjectName(QStringLiteral("hdrIconBtn"));
    m_refreshBtn->setText(QStringLiteral("↻"));
    m_refreshBtn->setToolTip(UiLanguage::text("刷新列表"));
    m_refreshBtn->setMinimumSize(26, 26);
    AdaptiveUi::fitButton(m_refreshBtn);
    m_refreshBtn->setCursor(Qt::PointingHandCursor);
    m_refreshBtn->hide();
    connect(m_refreshBtn, &QToolButton::clicked, this, [this] {
        if (m_currentPage == PageWifi) refreshWifi(true);
        else refreshCurrentPage();
    });
    hdrRow->addWidget(m_refreshBtn);

    m_closeBtn = makeHeaderButton(header, QStringLiteral("hdrIconBtn"), FloatingIcons::Close, QColor("#cbd5e1"),
                            UiLanguage::text("关闭控制中心"));
    m_closeBtn->setProperty("role", QStringLiteral("close"));
    m_closeBtn->setAccessibleName(UiLanguage::text("关闭控制中心"));
    connect(m_closeBtn, &QToolButton::clicked, this, &QWidget::hide);
    hdrRow->addWidget(m_closeBtn);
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
    m_stack->addWidget(scrollablePage(buildHomePage(m_stack)));
    m_stack->addWidget(scrollablePage(buildWifiPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildHotspotPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildBluetoothPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildMihomoPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildCellularPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildNotificationsPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildDisplayPage(m_stack)));
    m_stack->addWidget(scrollablePage(buildTailscalePage(m_stack)));
    root->addWidget(m_stack, 1);
}
