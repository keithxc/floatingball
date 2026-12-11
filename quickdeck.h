#pragma once

#include "foregroundaction.h"

#include <QPoint>
#include <QWidget>

class QLabel;
class QSlider;
class QScreen;
class QTimer;
class QToolButton;

// Touch-first Control Deck anchored beside FloatingBall. Non-activating so
// every large 48pt+ touch tile acts directly on the currently active window
// (replacing tiny 12pt macOS traffic lights & multi-key desktop shortcuts).
class QuickDeck : public QWidget {
    Q_OBJECT
public:
    explicit QuickDeck(QWidget *parent = nullptr);

    void reveal(const QPoint &anchor, bool toggle = true, ForegroundAction::Target target = {});

signals:
    void captureRequested();
    void recordRequested();
    void settingsRequested();
    void audioStateChanged(int percent, bool muted);
    void brightnessStateChanged(int percent);

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    friend class UxSecurityTest;
    friend class AdaptiveUiGuardTest;
    ForegroundAction::Target m_target;
    void fitToScreen(QScreen *screen);
    void syncVolume();
    void acceptVolume(quint64 revision, int percent, bool muted, bool supported);
    void acceptBrightness(quint64 revision, int percent, bool supported);
    void syncBrightness();
    void applyAudioVisuals(int percent, bool muted, bool supported);

    QToolButton *m_closeWindow = nullptr;
    QToolButton *m_paste = nullptr;
    QSlider *m_volumeSlider = nullptr;
    QLabel *m_volumeValue = nullptr;
    QToolButton *m_muteBtn = nullptr;
    QTimer *m_volumeDebounce = nullptr;
    QWidget *m_brightnessRow = nullptr;
    QSlider *m_brightnessSlider = nullptr;
    QLabel *m_brightnessValue = nullptr;
    QTimer *m_brightnessDebounce = nullptr;
    quint64 m_volumeRevision = 0;
    quint64 m_brightnessRevision = 0;
    int m_pendingVolume = 60;
    int m_pendingBrightness = 70;
    QMetaObject::Connection m_screenDestroyed;
    QPoint m_anchor;
    bool m_muted = false;
    int m_lastVolume = 60;
};
