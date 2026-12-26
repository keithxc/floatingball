#pragma once

#include "display_brightness.h"
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <functional>

class CapsuleSlider;
class QLabel;
class QLayout;
class QTimer;
class QToolButton;
class QWidget;

// Shared Home/page model. QObject ownership cancels outstanding callbacks on close.
// No Q_OBJECT: this helper needs neither signals nor a new moc target.
class DisplayBrightnessState final : public QObject
{
public:
    explicit DisplayBrightnessState(QObject *parent);
    void attachHome(CapsuleSlider *slider, QWidget *fallback, QToolButton *entry);
    QWidget *buildPage(QWidget *parent);
    void refresh();
    bool hasPendingBrightnessWrites() const;
    std::function<void(int, bool)> onTelemetry;
    std::function<void()> onOpenPage;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    struct Display {
        DisplayBrightnessInfo info;
        QTimer *timer = nullptr;
        quint64 revision = 0;
        QPointer<QWidget> card;
        QPointer<QLabel> name;
        QPointer<QLabel> badges;
        QPointer<QLabel> unsupported;
        QPointer<CapsuleSlider> slider;
    };
    void accept(quint64 sequence, const QHash<QString, quint64> &revisions,
                const QList<DisplayBrightnessInfo> &displays);
    void edit(const QString &id, int percent);
    void render();
    void renderCard(Display &display);
    void publishTelemetry(bool userEdit = false);
    void watch(CapsuleSlider *slider);
    QString representativeId() const;
    bool usable(const DisplayBrightnessInfo &info) const;

    QHash<QString, Display> m_displays;
    QStringList m_order;
    QSet<QString> m_blockedIds;
    QString m_homeId;
    quint64 m_querySequence = 0;
    quint64 m_nextRevision = 0;
    QSet<QObject *> m_pressed;
    std::function<void()> m_deferredRead;
    QPointer<CapsuleSlider> m_home;
    QPointer<QWidget> m_fallback;
    QPointer<QToolButton> m_entry;
    QPointer<QWidget> m_page;
    QPointer<QLabel> m_summary;
    QPointer<QLabel> m_empty;
    QPointer<QLayout> m_cards;
    int m_lastTelemetry = -1;
    bool m_lastAvailable = false;
    bool m_hasTelemetry = false;
    bool m_hasModel = false;
};
