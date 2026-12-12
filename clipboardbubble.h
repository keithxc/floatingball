#pragma once

#include "foregroundaction.h"

#include <QImage>
#include <QList>
#include <QPoint>
#include <QWidget>

class ClipboardReader;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QToolButton;

// Touch-first in-memory clipboard pinboard and scratch notes.
// Copy-and-dismiss leaves paste to an explicit action in the destination.
class ClipboardBubble : public QWidget {
    Q_OBJECT
public:
    struct Item {
        QString text;
        QImage image;
        bool pinned = false;
        quint64 id = 0;
    };

    explicit ClipboardBubble(QWidget *parent = nullptr);

    void reveal(const QPoint &anchor, bool toggle = true, ForegroundAction::Target target = {});
    bool recordText(const QString &text, bool pinned = false);
    int itemCount() const { return m_items.size(); }
    bool isRecordingEnabled() const;
    void setRecordingEnabled(bool enabled);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class UxSecurityTest;
    friend class AdaptiveUiGuardTest;
    ForegroundAction::Target m_target;
    void observeSystemClipboard();
    bool admitItem(Item item);
    void refreshList();
    void enableKeyboardMode(QWidget *initial);
    void copySelected(bool pasteIntoWindow);
    void togglePinSelected();
    void removeSelected();
    void clearUnpinned();
    void addQuickScratch();

    ClipboardReader *m_reader;
    QList<Item> m_items;
    quint64 m_nextItemId = 0;
    bool m_internalCopy = false;
    QCheckBox *m_recordToggle = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLineEdit *m_scratchEdit = nullptr;
    QWidget *m_scratchRow = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_status = nullptr;
    QToolButton *m_pasteNowBtn = nullptr;
};
