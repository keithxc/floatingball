#include "touch-ux-test-support.h"

#include "clipboardbubble.h"
#include "floatingball.h"
#include "quickdeck.h"

#include <QApplication>
#include <QListWidget>
#include <QSlider>
#include <QToolButton>

namespace TouchUxTest {
void runPanelSuite(QApplication &app, FloatingBall &ball, const QRect &bounds)
{
    // ------------------------------------------------------------------------
    // 4. ClipboardBubble & QuickDeck Touch Ergonomics
    // ------------------------------------------------------------------------
    {
        ClipboardBubble *clip = ball.clipboardBubble();
        clip->setRecordingEnabled(true);
        clip->recordText(QStringLiteral("Temporary snippet"), false);
        clip->recordText(QStringLiteral("Pinned SSH command"), true);
        clip->reveal(bounds.center(), false);
        app.processEvents();

        auto *list = clip->findChild<QListWidget *>("clipHistoryList");
        check(list && list->count() >= 2 && list->item(0)->text().startsWith(QStringLiteral("★ ")),
              "ClipboardBubble displays pinned items above transient history");

        clip->findChild<QToolButton *>("clipClearBtn")->click();
        check(list->count() == 1 && list->item(0)->text().contains(QStringLiteral("Pinned SSH command")),
              "clearing unpinned clipboard items preserves pinned entries");
        clip->hide();

        QuickDeck *deck = ball.quickDeck();
        deck->reveal(bounds.center(), false);
        app.processEvents();
        int touchTiles = 0;
        for (QToolButton *b : deck->findChildren<QToolButton *>()) {
            if (!b->property("tileId").toString().isEmpty() && b->height() >= 54)
                ++touchTiles;
        }
        check(touchTiles >= 12 && deck->findChild<QSlider *>("deckVolumeSlider") != nullptr,
              "QuickDeck renders 12 large touch window/navigation tiles and volume slider");
        deck->hide();
    }
}
} // namespace TouchUxTest
