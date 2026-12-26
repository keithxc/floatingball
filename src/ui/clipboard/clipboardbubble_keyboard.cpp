#include "clipboardbubble.h"
#include "panelkeyboard.h"
#include "adaptive_ui.h"
#include "uilanguage.h"
#include <QLabel>
#include <QToolButton>
#include <QKeyEvent>
#include <QLineEdit>

void ClipboardBubble::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool ClipboardBubble::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_filterEdit || watched == m_scratchEdit) &&
        event->type() == QEvent::MouseButtonPress && isVisible()) {
        enableKeyboardMode(static_cast<QWidget *>(watched));
    }
    return QWidget::eventFilter(watched, event);
}

void ClipboardBubble::enableKeyboardMode(QWidget *initial)
{
    // A keyboard-accepting surface cannot use foreground-validated paste while
    // it owns focus. Copy-and-close remains fully usable without mistargeting.
    m_pasteNowBtn->setText(UiLanguage::text("复制并收起"));
    m_pasteNowBtn->setAccessibleName(m_pasteNowBtn->text());
    m_status->setText(UiLanguage::text("键盘模式：选择记录后按 Enter 复制并收起"));
    AdaptiveUi::fitButton(m_pasteNowBtn);
    PanelKeyboard::begin(this, initial);
}
