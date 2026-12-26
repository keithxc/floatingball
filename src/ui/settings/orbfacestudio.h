#ifndef ORBFACESTUDIO_H
#define ORBFACESTUDIO_H

#include "statusorbrenderer.h"
#include "systemstatus.h"

#include <QCheckBox>
#include <QFontMetrics>
#include <QPointer>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QTimer;
class SystemStatusMonitor;

// Keep the native checkbox text, accessibility and toggled signal while allowing
// long setting captions to wrap at the available viewport width.
class OrbSettingsCheckBox final : public QCheckBox {
public:
    explicit OrbSettingsCheckBox(const QString &text, QWidget *parent)
        : QCheckBox(text, parent)
    {
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        const int inset = indicatorInset();
        const QRect textRect = fontMetrics().boundingRect(
            QRect(0, 0, qMax(1, width - inset), 10000),
            Qt::TextWordWrap | Qt::TextShowMnemonic, text());
        return qMax(QCheckBox::sizeHint().height(), textRect.height() + 8);
    }
    QSize minimumSizeHint() const override {
        return QSize(indicatorInset() + fontMetrics().horizontalAdvance(QStringLiteral("MMMM")),
                     QCheckBox::sizeHint().height());
    }
    QRect captionRect() const {
        const QRect logical(indicatorInset(), 0, qMax(0, width() - indicatorInset()), height());
        return QStyle::visualRect(layoutDirection(), rect(), logical);
    }
protected:
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }
    void paintEvent(QPaintEvent *) override {
        QStylePainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        painter.drawControl(QStyle::CE_CheckBox, option);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                      QPalette::WindowText));
        painter.drawText(captionRect(), Qt::AlignVCenter | Qt::TextWordWrap | Qt::TextShowMnemonic, text());
    }
private:
    int indicatorInset() const {
        return style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, this)
             + style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, this) + 4;
    }
};

class OrbPreviewCanvas final : public QWidget {
    Q_OBJECT
public:
    explicit OrbPreviewCanvas(QWidget *parent = nullptr);

    void setFaceConfig(const StatusOrbRenderer::FaceConfig &cfg);
    void setSnapshot(const SystemStatusSnapshot &snapshot);
    void setDiameter(int diameterPx);
    void setStatusOrbEnabled(bool enabled);
    void setSimulateAlerts(bool simulate);

    SystemStatusSnapshot effectiveSnapshot() const;
    int diameter() const { return m_diameter; }
    bool statusOrbEnabled() const { return m_statusOrbEnabled; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    StatusOrbRenderer::FaceConfig m_config;
    SystemStatusSnapshot m_liveSnapshot;
    int m_diameter = 60;
    bool m_statusOrbEnabled = true;
    bool m_simulateAlerts = false;
};

class OrbFaceStudio final : public QWidget {
    Q_OBJECT
public:
    explicit OrbFaceStudio(SystemStatusMonitor *monitor,
                           const StatusOrbRenderer::FaceConfig &initialConfig,
                           int initialDiameter,
                           bool statusOrbEnabled,
                           QWidget *parent = nullptr);

    StatusOrbRenderer::FaceConfig config() const;
    void setConfig(const StatusOrbRenderer::FaceConfig &cfg);
    void resetDefaults();
    void setDiameter(int diameterPx);
    void setStatusOrbEnabled(bool enabled);
    void setSimulateAlerts(bool simulate);
    OrbPreviewCanvas *previewCanvas() const { return m_canvas; }
    void stopLivePreview();

signals:
    void configChanged(const StatusOrbRenderer::FaceConfig &cfg);

private:
    void syncUiFromConfig(const StatusOrbRenderer::FaceConfig &cfg);
    void updatePreviewAndTooltip();
    void applyPreset(const QString &presetId);

    QPointer<SystemStatusMonitor> m_monitor;
    OrbPreviewCanvas *m_canvas = nullptr;
    QComboBox *m_topCombo = nullptr;
    QComboBox *m_leftCombo = nullptr;
    QComboBox *m_rightCombo = nullptr;
    QComboBox *m_bottomCombo = nullptr;
    QComboBox *m_centerCombo = nullptr;
    QComboBox *m_themeCombo = nullptr;
    QCheckBox *m_privacyCheck = nullptr;
    QCheckBox *m_radarCheck = nullptr;
    QCheckBox *m_simulateCheck = nullptr;
    QLabel *m_tooltipPreview = nullptr;
    QLabel *m_previewCaption = nullptr;
    QTimer *m_liveTimer = nullptr;
    QMetaObject::Connection m_monitorConnection;
    bool m_updatingUi = false;
};

#endif // ORBFACESTUDIO_H
