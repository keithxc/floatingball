#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "systemstatus.h"
#include "touchscroll.h"
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

using namespace SystemPopoverUi;

QWidget *SystemPopover::buildNotificationsPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    auto *bar = new QWidget(page);
    bar->setObjectName(QStringLiteral("bentoGroup"));
    auto *bl = new QVBoxLayout(bar);
    m_notifActions = new AdaptiveUi::AdaptiveOverflowBar(bar, UiLanguage::text("更多操作"));
    bl->setContentsMargins(10, 6, 8, 6);
    bl->setSpacing(6);

    m_notifCountLbl = new QLabel(UiLanguage::text("暂无通知"), bar);
    m_notifCountLbl->setObjectName(QStringLiteral("ccMeta"));
    AdaptiveUi::configureWrapLabel(m_notifCountLbl);
    bl->addWidget(m_notifCountLbl, 1);

    m_notifMarkAllBtn = new QToolButton(bar);
    m_notifMarkAllBtn->setObjectName(QStringLiteral("tabBtn"));
    m_notifMarkAllBtn->setText(UiLanguage::text("全部已读"));
    AdaptiveUi::fitButton(m_notifMarkAllBtn);
    m_notifMarkAllBtn->setCursor(Qt::PointingHandCursor);
    connect(m_notifMarkAllBtn, &QToolButton::clicked, this, [this] {
        if (!m_monitor) return;
        m_monitor->clearNotifications();
        rebuildNotificationsView();
    });
    m_notifActions->addButton(m_notifMarkAllBtn, 10);

    m_notifClearAllBtn = new QToolButton(bar);
    m_notifClearAllBtn->setObjectName(QStringLiteral("tabBtn"));
    m_notifClearAllBtn->setText(UiLanguage::text("清空"));
    AdaptiveUi::fitButton(m_notifClearAllBtn);
    m_notifClearAllBtn->setCursor(Qt::PointingHandCursor);
    connect(m_notifClearAllBtn, &QToolButton::clicked, this, [this] {
        if (!m_monitor) return;
        m_monitor->clearAllNotifications();
        rebuildNotificationsView();
    });
    m_notifActions->addButton(m_notifClearAllBtn);
    bl->addWidget(m_notifActions);
    v->addWidget(bar);

    auto *scroll = makeTouchScrollArea(page, &m_notifListLayout);
    if (auto *ts = TouchScrollController::install(scroll)) {
        ts->onHorizontalSwipe = [this](int d) { if (d < 0) showPage(PageHome); };
    }
    v->addWidget(scroll, 1);
    return page;
}

void SystemPopover::rebuildNotificationsView()
{
    if (!m_notifListLayout) return;
    clearLayout(m_notifListLayout);
    if (!m_monitor) return;

    const QList<NotificationItem> items = m_monitor->notifications();
    int unread = 0;
    for (const NotificationItem &n : items) {
        if (n.unread) ++unread;
    }

    if (m_notifCountLbl) {
        if (items.isEmpty()) {
            m_notifCountLbl->setText(m_monitor->snapshot().dndEnabled
                                         ? UiLanguage::text("勿扰已开启 · 暂无通知")
                                         : UiLanguage::text("暂无通知"));
        } else if (unread > 0) {
            m_notifCountLbl->setText(UiLanguage::text("%1 条通知 · %2 条未读").arg(items.size()).arg(unread));
        } else {
            m_notifCountLbl->setText(UiLanguage::text("%1 条历史通知 · 全部已读").arg(items.size()));
        }
    }
    m_notifActions->setButtonVisible(m_notifMarkAllBtn, unread > 0);
    m_notifActions->setButtonVisible(m_notifClearAllBtn, !items.isEmpty());

    if (items.isEmpty()) {
        auto *empty = new QLabel(UiLanguage::text("所有消息均已处理完毕\n新通知会自动显示在主球与此处"),
                                 m_notifListLayout->parentWidget());
        empty->setObjectName(QStringLiteral("ccSub"));
        empty->setAlignment(Qt::AlignCenter);
        AdaptiveUi::configureWrapLabel(empty);
        empty->setMinimumHeight(140);
        m_notifListLayout->addWidget(empty);
        m_notifListLayout->addStretch(1);
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    auto formatAge = [&now](const QDateTime &ts) -> QString {
        if (!ts.isValid()) return QString();
        const qint64 secs = ts.secsTo(now);
        if (secs < 45) return UiLanguage::text("刚刚");
        if (secs < 3600) return UiLanguage::text("%1分钟前").arg(qMax<qint64>(1, secs / 60));
        return ts.toString(QStringLiteral("HH:mm"));
    };

    for (const NotificationItem &item : items) {
        auto *rowWrap = new QWidget(m_notifListLayout->parentWidget());
        auto *outerRow = new QHBoxLayout(rowWrap);
        outerRow->setContentsMargins(0, 0, 0, 0);
        outerRow->setSpacing(5);

        auto *cardBtn = new LayoutButton(rowWrap);
        cardBtn->setAccessibleName(item.displayAppName() + QStringLiteral(" · ") + item.previewText());
        cardBtn->setObjectName(QStringLiteral("notifCardBtn"));
        cardBtn->setProperty("unread", item.unread ? QStringLiteral("true") : QStringLiteral("false"));
        cardBtn->setCursor(Qt::PointingHandCursor);
        cardBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

        auto *cl = new QHBoxLayout(cardBtn);
        cl->setContentsMargins(9, 8, 9, 8);
        cl->setSpacing(8);

        auto *icoLbl = new QLabel(cardBtn);
        icoLbl->setFixedSize(28, 28);
        icoLbl->setAlignment(Qt::AlignCenter);
        icoLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        const QIcon ico = item.icon.isNull()
            ? FloatingIcons::make(FloatingIcons::Bell, QColor("#fda4af"), 22)
            : item.icon;
        icoLbl->setPixmap(ico.pixmap(26, 26));
        cl->addWidget(icoLbl, 0, Qt::AlignTop);

        auto *textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto *metaRow = new QHBoxLayout();
        metaRow->setContentsMargins(0, 0, 0, 0);
        metaRow->setSpacing(4);
        auto *appLbl = new QLabel(
            (item.unread ? QStringLiteral("● ") : QString()) + item.displayAppName(),
            cardBtn);
        appLbl->setStyleSheet(item.unread
            ? QStringLiteral("color:#ff8fa3; font-weight:700;")
            : QStringLiteral("color:#cbd5e1; font-weight:600;"));
        AdaptiveUi::configureElidedDataLabel(appLbl, (item.unread ? QStringLiteral("● ") : QString()) + item.displayAppName());
        appLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        metaRow->addWidget(appLbl, 1);

        auto *timeLbl = new QLabel(formatAge(item.timestamp), cardBtn);
        timeLbl->setObjectName(QStringLiteral("ccSub"));
        setStatusText(timeLbl, formatAge(item.timestamp));
        timeLbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        timeLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        metaRow->addWidget(timeLbl);
        textCol->addLayout(metaRow);

        const QString titleStr = !item.summary.isEmpty() ? item.summary : item.body;
        if (!titleStr.isEmpty()) {
            auto *sumLbl = new QLabel(titleStr, cardBtn);
            sumLbl->setObjectName(QStringLiteral("rowTitle"));
            sumLbl->setWordWrap(true);
            AdaptiveUi::configureElidedDataLabel(sumLbl, titleStr);
            sumLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
            textCol->addWidget(sumLbl);
        }
        if (!item.body.isEmpty() && item.body != item.summary) {
            auto *bodyLbl = new QLabel(item.body, cardBtn);
            bodyLbl->setObjectName(QStringLiteral("rowSub"));
            bodyLbl->setWordWrap(true);
            AdaptiveUi::configureElidedDataLabel(bodyLbl, item.body);
            bodyLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
            textCol->addWidget(bodyLbl);
        }
        cl->addLayout(textCol, 1);

        connect(cardBtn, &QPushButton::clicked, this, [this, item] {
            if (m_monitor) m_monitor->markNotificationRead(item.seqId);
            hide();
            emit notificationActivated(item);
        });
        outerRow->addWidget(cardBtn, 1);

        auto *dismissBtn = new SmoothCircleButton(rowWrap);
        dismissBtn->setObjectName(QStringLiteral("notifDismissBtn"));
        dismissBtn->setCircleColors(QColor(255, 255, 255, 10), QColor(255, 255, 255, 18),
                                    QColor(244, 63, 94, 75), QColor(251, 113, 133, 130));
        dismissBtn->setVectorIcon(FloatingIcons::Close, QColor("#cbd5e1"), 12);
        dismissBtn->setMinimumSize(24, 24);
        AdaptiveUi::fitButton(dismissBtn);
        dismissBtn->setCursor(Qt::PointingHandCursor);
        dismissBtn->setToolTip(UiLanguage::text("清除此通知"));
        connect(dismissBtn, &QToolButton::clicked, this, [this, seqId = item.seqId] {
            if (m_monitor) m_monitor->dismissNotification(seqId);
            rebuildNotificationsView();
        });
        outerRow->addWidget(dismissBtn, 0, Qt::AlignVCenter);

        attachTouchScroll(m_notifListLayout, cardBtn);
        m_notifListLayout->addWidget(rowWrap);
    }
    m_notifListLayout->addStretch(1);
}
