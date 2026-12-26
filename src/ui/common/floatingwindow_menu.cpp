#include "floatingwindow.h"
#include "floatingwindow_menu_p.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QVariant>

namespace FloatingWindow::Detail {

QAction *execLayerMenu(QMenu *menu, const std::function<void()> &present)
{
    QEventLoop loop;
    QPointer<QMenu> live(menu);
    QPointer<QAction> chosen;
    bool finished = false;
    const auto finish = [&] { finished = true; loop.quit(); };
    QObject::connect(menu, &QMenu::triggered, &loop, [&](QAction *action) {
        chosen = action;
        finish();
        if (live) live->close();
    });
    QObject::connect(menu, &QMenu::aboutToHide, &loop, finish);
    QObject::connect(menu, &QObject::destroyed, &loop, finish);
    present();
    if (!finished && live && live->isVisible()) loop.exec();
    return chosen.data();
}
} // namespace FloatingWindow::Detail

#ifdef FLOATINGBALL_LAYER_SHELL
namespace {
class WaylandMenuFilter final : public QObject {
public:
    explicit WaylandMenuFilter(QMenu *menu) : QObject(menu), m_menu(menu)
    {
        m_grace.setSingleShot(true);
        menu->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (!m_menu) return false;
        if (event->type() == QEvent::Show) m_grace.start(140);
        if (event->type() == QEvent::WindowDeactivate && !m_grace.isActive()) {
            // Keep open while a child submenu has focus
            for (QMenu *sub : m_menu->findChildren<QMenu *>()) {
                if (sub && sub->isVisible()) return false;
            }
            m_menu->close();
            return true;
        } else if (event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Escape) {
                m_menu->close();
                return true;
            }
        }
        return false;
    }

private:
    QPointer<QMenu> m_menu;
    QTimer m_grace;
};

void prepareWaylandMenu(QMenu *menu, const QPoint &globalPos)
{
    const QPointer<QMenu> live(menu);
    if (!live) return;
    if (menu->styleSheet().isEmpty()) {
        menu->setStyleSheet(QStringLiteral(
            "QMenu { background:rgba(20,24,34,242); color:#f1f5f9;"
            "        border:1px solid rgba(255,255,255,44); border-radius:14px; padding:6px 4px;"
            "        font-size:13px; }"
            "QMenu::item { padding:8px 16px; border-radius:9px; margin:1px 4px; }"
            "QMenu::item:selected { background:rgba(59,130,246,165); color:#ffffff; }"
            "QMenu::item:disabled { color:rgba(148,163,184,135); }"
            "QMenu::separator { height:1px; background:rgba(255,255,255,26); margin:5px 12px; }"
            "QMenu::indicator { width:14px; height:14px; margin-left:6px; }"));
    }
    if (!live) return;
    menu->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    if (!live) return;
    menu->setAttribute(Qt::WA_TranslucentBackground, true);
    if (!live) return;
    menu->setProperty("floatingballSurface", true);
    if (!live) return;
    menu->setProperty("panelBlurInset", 2);
    if (!live) return;
    menu->setProperty("panelBlurRadius", 14);
    if (!live) return;
    FloatingWindow::prepare(menu, true);

    if (!live) return;
    // Flatten nested submenus gently or prepare them as LayerShellQt overlays too
    QList<QPointer<QMenu>> submenus;
    for (auto *sub : menu->findChildren<QMenu *>()) submenus.append(sub);
    for (const auto &sub : submenus) {
        if (!live) return;
        if (sub && !sub->property("floatingballLayerShell").toBool()) {
            sub->setStyleSheet(menu->styleSheet());
            if (sub) sub->setAttribute(Qt::WA_TranslucentBackground, true);
            if (sub) sub->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
            if (sub) FloatingWindow::prepare(sub, true);
        }
    }

    if (!live) return;
    QPointer<QScreen> scr = QGuiApplication::screenAt(globalPos);
    if (!FloatingWindow::isValidScreen(scr)) {
        for (QScreen *cand : QGuiApplication::screens()) {
            if (FloatingWindow::isValidScreen(cand)) { scr = cand; break; }
        }
    }
    if (FloatingWindow::isValidScreen(scr)) {
        menu->setProperty("floatingballAssignedScreen", QVariant::fromValue(scr.data()));
    }

    if (!live) return;
    menu->adjustSize();
    if (!live) return;
    const QSize sz = menu->sizeHint().expandedTo(menu->size());
    menu->resize(sz);
    if (!live) return;
    if (FloatingWindow::isValidScreen(scr)) {
        const QRect b = scr->availableGeometry();
        const int x = qBound(b.left() + 6, globalPos.x(), qMax(b.left() + 6, b.right() - sz.width() - 6));
        const int y = qBound(b.top() + 6, globalPos.y(), qMax(b.top() + 6, b.bottom() - sz.height() - 6));
        menu->move(x, y);
    } else {
        menu->move(globalPos);
    }

    if (!live) return;
    if (!menu->property("floatingballWaylandMenuFilter").toBool()) {
        new WaylandMenuFilter(menu);
        menu->setProperty("floatingballWaylandMenuFilter", true);
    }
}
void presentWaylandMenu(QMenu *menu, const QPoint &pos)
{
    QPointer<QMenu> live(menu);
    prepareWaylandMenu(menu, pos);
    if (live) live->show();
    if (live && live->isVisible()) live->raise();
    if (live && live->isVisible()) live->activateWindow();
}
} // namespace
#endif

QAction *FloatingWindow::execPopupMenu(QMenu *menu, const QPoint &globalPos)
{
    if (!menu) return nullptr;
#ifdef FLOATINGBALL_LAYER_SHELL
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland")))
        return Detail::execLayerMenu(menu, [&] { presentWaylandMenu(menu, globalPos); });
#endif
    return menu->exec(globalPos);
}

void FloatingWindow::popupMenu(QMenu *menu, const QPoint &globalPos)
{
    if (!menu) return;
#ifdef FLOATINGBALL_LAYER_SHELL
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        QObject::connect(menu, &QMenu::triggered, menu, &QMenu::close, Qt::UniqueConnection);
        presentWaylandMenu(menu, globalPos);
        return;
    }
#endif
    menu->popup(globalPos);
}
