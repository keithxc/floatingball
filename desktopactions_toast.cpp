#include "desktopactions.h"
#include "floatingwindow.h"
#include "motionpreferences.h"

#include <QApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

namespace DesktopActions {

namespace {

class FloatingToast final : public QWidget {
public:
    FloatingToast()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint |
                           Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput)
    {
        setObjectName(QStringLiteral("floatingballToast"));
        setProperty("floatingballSurface", true);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_MacAlwaysShowToolWindow);
        setFixedSize(180, 36);

        m_anim = new QVariantAnimation(this);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_progress = v.toReal();
            updatePosition();
            update();
        });
        connect(m_anim, &QVariantAnimation::finished, this, [this] {
            if (!m_visibleWanted) hide();
        });
        m_hideTimer = new QTimer(this);
        m_hideTimer->setSingleShot(true);
        connect(m_hideTimer, &QTimer::timeout, this, [this] {
            m_visibleWanted = false;
            animateTo(0.0, 180);
        });
    }

    void present(const QString &text, const QPoint &anchor)
    {
        if (text.isEmpty() || QGuiApplication::platformName() == QStringLiteral("offscreen")) return;
        m_text = text;
        QFont f = font();
        f.setPointSize(12);
        f.setWeight(QFont::DemiBold);
        setFont(f);

        const int w = qBound(140, fontMetrics().horizontalAdvance(m_text) + 38, 520);
        const int h = qMax(36, fontMetrics().height() + 18);
        setFixedSize(w, h);

        QScreen *screen = anchor.isNull() ? nullptr : QGuiApplication::screenAt(anchor);
        if (!FloatingWindow::isValidScreen(screen)) screen = QGuiApplication::primaryScreen();
        if (!FloatingWindow::isValidScreen(screen)) {
            for (QScreen *cand : QGuiApplication::screens()) {
                if (FloatingWindow::isValidScreen(cand)) { screen = cand; break; }
            }
        }
        if (FloatingWindow::isValidScreen(screen)) {
            const QRect bounds = screen->availableGeometry();
            m_targetPos = QPoint(bounds.center().x() - w / 2, bounds.top() + 18);
            if (!isVisible()) {
                m_progress = 0.0;
                updatePosition();
            } else {
                move(m_targetPos);
            }
            setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));
        } else if (!isVisible()) {
            m_progress = 0.0;
            updatePosition();
        }
        FloatingWindow::prepare(this, false);
        m_visibleWanted = true;
        if (!isVisible()) {
            show();
        }
        raise();
        animateTo(1.0, 160);
        m_hideTimer->start(1650);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(qBound(0.0, m_progress, 1.0));
        const QRectF pill = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        p.setPen(QPen(QColor(255, 255, 255, 58), 1.0));
        p.setBrush(QColor(20, 23, 30, 232));
        p.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);
        p.setPen(QColor("#f4f7fc"));
        p.setFont(font());
        p.drawText(rect().adjusted(14, 0, -14, 0), Qt::AlignCenter,
                   fontMetrics().elidedText(m_text, Qt::ElideRight, width() - 28));
    }

private:
    void updatePosition()
    {
        const int offset = MotionPreferences::reduced()
            ? 0 : qRound((1.0 - m_progress) * -8.0);
        move(m_targetPos + QPoint(0, offset));
    }

    void animateTo(qreal end, int duration)
    {
        m_anim->stop();
        m_anim->setStartValue(m_progress);
        m_anim->setEndValue(end);
        m_anim->setDuration(duration);
        m_anim->setEasingCurve(end > m_progress ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
        m_anim->start();
    }
    QVariantAnimation *m_anim = nullptr;
    QTimer *m_hideTimer = nullptr;
    QString m_text;
    QPoint m_targetPos;
    qreal m_progress = 0.0;
    bool m_visibleWanted = false;
};

} // namespace

void showToast(const QString &message, const QPoint &anchor)
{
    static QPointer<FloatingToast> toast;
    if (!toast && qApp) {
        toast = new FloatingToast();
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, toast, &QObject::deleteLater);
    }
    if (toast) toast->present(message, anchor);
}

} // namespace DesktopActions
