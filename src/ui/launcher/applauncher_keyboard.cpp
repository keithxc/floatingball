#include "applauncher.h"
#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QScrollArea>
#include <QTimer>

void AppLauncherPopover::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (!m_searchEdit->text().isEmpty()) {
            m_searchEdit->clear();
        } else {
            hide();
        }
        return;
    }

    if (QApplication::focusWidget() == this &&
        (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        const bool forceNew = (event->modifiers() & Qt::ShiftModifier) != 0;
        if (!m_scrubSelectedAppId.isEmpty()) {
            for (const DockAppEntry &e : m_filteredApps) {
                if (e.id == m_scrubSelectedAppId) {
                    activateApp(e, forceNew);
                    return;
                }
            }
        }
        if (!m_filteredApps.isEmpty()) {
            activateApp(m_filteredApps.first(), forceNew);
            return;
        }
    }

    if (QApplication::focusWidget() == this && m_searchEdit->text().isEmpty() &&
        (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)) {
        const int delta = event->key() == Qt::Key_Left ? -1 : 1;
        stepCategory(delta);
        return;
    }

    // Instant physical-keyboard search without requiring an explicit tap on the input box
    const QString txt = event->text();
    if (QApplication::focusWidget() == this && !txt.isEmpty() && txt.at(0).isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        m_searchEdit->setFocus(Qt::ActiveWindowFocusReason);
        m_searchEdit->insert(txt);
        return;
    }

    QWidget::keyPressEvent(event);
}

bool AppLauncherPopover::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_card &&
        (event->type() == QEvent::MouseButtonPress ||
         event->type() == QEvent::MouseMove ||
         event->type() == QEvent::MouseButtonRelease)) {
        if (tryForwardBezelEvent(m_card, static_cast<QMouseEvent *>(event))) return true;
    }

    if (m_gridScroll && watched == m_gridScroll->viewport()) {
        if (event->type() == QEvent::Wheel && m_scrollSpringTimer && m_scrollSpringTimer->isActive()) {
            m_scrollSpringTimer->stop();
        } else if (event->type() == QEvent::Resize) {
            if (auto *empty = m_gridScroll->widget()->findChild<QLabel *>(QStringLiteral("launcherEmpty")))
                empty->setMaximumWidth(qMax(1, m_gridScroll->viewport()->width() - 12));
        }
    }

    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (!m_filteredApps.isEmpty()) {
                activateApp(m_filteredApps.first(), (ke->modifiers() & Qt::ShiftModifier) != 0);
                return true;
            }
        } else if (ke->key() == Qt::Key_Escape) {
            if (!m_searchEdit->text().isEmpty()) m_searchEdit->clear();
            else hide();
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}
