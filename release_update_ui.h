#pragma once

#include <QToolButton>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class ReleaseUpdateChecker;
namespace AdaptiveUi { class AdaptiveOverflowBar; }

namespace ReleaseUpdateUi {

// Only the profile transaction applies the checkbox value. Refreshing release
// state must never overwrite an unsaved preference in an open Settings dialog.
class UpdateCard final : public QWidget
{
    Q_OBJECT
public:
    explicit UpdateCard(QWidget *parent = nullptr, ReleaseUpdateChecker *checker = nullptr);
    QCheckBox *autoCheckBox() const { return m_auto; }
    void focusHeading();
    void refresh();
protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
private:
    ReleaseUpdateChecker *m_checker;
    QLabel *m_title, *m_current, *m_latest, *m_status, *m_urgency, *m_date;
    QLabel *m_hint, *m_privacy;
    QPlainTextEdit *m_notice;
    QCheckBox *m_auto;
    AdaptiveUi::AdaptiveOverflowBar *m_actions;
    QPushButton *m_check, *m_open, *m_ignore, *m_restore;
    bool m_ready = false;
};

// No dismiss/ignore action: critical releases remain visible on every page.
class CriticalBanner final : public QWidget
{
    Q_OBJECT
public:
    explicit CriticalBanner(QWidget *parent = nullptr, ReleaseUpdateChecker *checker = nullptr);
    void refresh();
protected:
    void changeEvent(QEvent *event) override;
private:
    ReleaseUpdateChecker *m_checker;
    QLabel *m_title;
    QPushButton *m_open;
    bool m_ready = false;
};

class Badge final : public QToolButton
{
    Q_OBJECT
public:
    explicit Badge(AdaptiveUi::AdaptiveOverflowBar *bar, ReleaseUpdateChecker *checker = nullptr);
    void refresh();
protected:
    void changeEvent(QEvent *event) override;
private:
    AdaptiveUi::AdaptiveOverflowBar *m_bar;
    ReleaseUpdateChecker *m_checker;
    int m_baseBarMinimumWidth;
    bool m_ready = false;
};

} // namespace ReleaseUpdateUi
