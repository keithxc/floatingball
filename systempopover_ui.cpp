#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace SystemPopoverUi {

QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                            const QColor &ink, const QString &tip)
{
    auto *b = new QToolButton(parent);
    b->setObjectName(objName);
    b->setIcon(FloatingIcons::make(icon, ink, 14));
    b->setIconSize(QSize(14, 14));
    b->setToolTip(tip);
    b->setFixedSize(28, 28);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QWidget *makeIosSwitchCard(QWidget *parent, const QString &label, IosToggleSwitch **outToggle,
                           const QColor &onColor)
{
    auto *card = new QWidget(parent);
    card->setObjectName(QStringLiteral("bentoGroup"));
    card->setFixedHeight(46);
    auto *hl = new QHBoxLayout(card);
    hl->setContentsMargins(12, 6, 10, 6);
    hl->setSpacing(8);
    auto *lbl = new QLabel(label, card);
    lbl->setObjectName(QStringLiteral("rowTitle"));
    hl->addWidget(lbl, 1);
    auto *sw = new IosToggleSwitch(card);
    sw->setOnColor(onColor);
    hl->addWidget(sw);
    if (outToggle) *outToggle = sw;
    return card;
}

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QWidget *w = it->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete it;
    }
}

void repolish(QWidget *w)
{
    if (!w || !w->style()) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
}

QScrollArea *makeTouchScrollArea(QWidget *parent, QVBoxLayout **outInnerLayout)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 6px; background: transparent; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,46); border-radius: 3px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"));
    auto *container = new QWidget(scroll);
    container->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *vbox = new QVBoxLayout(container);
    vbox->setContentsMargins(0, 2, 4, 2);
    vbox->setSpacing(6);
    scroll->setWidget(container);
    TouchScrollController::install(scroll);
    if (outInnerLayout) *outInnerLayout = vbox;
    return scroll;
}

void attachTouchScroll(QLayout *innerLayout, QWidget *row)
{
    if (!innerLayout || !row) return;
    QWidget *p = innerLayout->parentWidget();
    while (p) {
        if (auto *sa = qobject_cast<QScrollArea *>(p)) {
            if (auto *ctrl = TouchScrollController::install(sa))
                ctrl->attachWidget(row);
            return;
        }
        p = p->parentWidget();
    }
}

void styleCircleBadge(QLabel *badge, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                      int size, const QColor &rimColor)
{
    if (!badge) return;
    badge->setFixedSize(size, size);
    badge->setAlignment(Qt::AlignCenter);
    badge->setPixmap(FloatingIcons::make(icon, fg, size - 14).pixmap(size - 14, size - 14));
    badge->setStyleSheet(QStringLiteral("background:%1; border-radius:%2px; border:1px solid %3;")
                             .arg(bg.name(QColor::HexArgb))
                             .arg(size / 2)
                             .arg(rimColor.name(QColor::HexArgb)));
}

void styleCircleOrbBtn(QToolButton *btn, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                       bool active, int size)
{
    if (!btn) return;
    btn->setFixedSize(size, size);
    btn->setIcon(FloatingIcons::make(icon, fg, size - 14));
    btn->setIconSize(QSize(size - 14, size - 14));
    const QString rim = active
        ? QColor(qMin(255, bg.red() + 68), qMin(255, bg.green() + 68), qMin(255, bg.blue() + 68), 148).name(QColor::HexArgb)
        : QStringLiteral("rgba(255,255,255,24)");
    btn->setStyleSheet(QStringLiteral(
                           "QToolButton { background:%1; border-radius:%2px; border:1px solid %3; }"
                           "QToolButton:hover { border:1px solid rgba(255,255,255,125); }")
                           .arg(bg.name(QColor::HexArgb))
                           .arg(size / 2)
                           .arg(rim));
}

QString elideText(const QString &text, int maxChars)
{
    if (text.size() <= maxChars) return text;
    return text.left(maxChars - 1) + QStringLiteral("…");
}

} // namespace SystemPopoverUi
