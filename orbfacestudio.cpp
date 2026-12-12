#include "orbfacestudio.h"
#include "uilanguage.h"
#include "adaptive_ui.h"
#include "adaptive_flow_layout.h"
#include "systemstatus.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGuiApplication>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QRadialGradient>
#include <QSignalBlocker>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace {

using StatusOrbRenderer::AccentTheme;
using StatusOrbRenderer::CenterMode;
using StatusOrbRenderer::FaceConfig;
using StatusOrbRenderer::MetricSlot;

QString shortSlotCaption(const QString &prefix, MetricSlot resolved, const SystemStatusSnapshot &st)
{
    switch (resolved) {
    case MetricSlot::Battery:     return UiLanguage::text("%1 · 电量 %2%").arg(prefix).arg(st.batteryPercent);
    case MetricSlot::Memory:      return UiLanguage::text("%1 · 内存 %2%").arg(prefix).arg(st.memoryPercent);
    case MetricSlot::Cpu:         return QStringLiteral("%1 · CPU %2%").arg(prefix).arg(st.cpuPercent);
    case MetricSlot::Disk:        return UiLanguage::text("%1 · 磁盘 %2%").arg(prefix).arg(st.diskPercent);
    case MetricSlot::Brightness:  return UiLanguage::text("%1 · 亮度 %2%").arg(prefix).arg(st.brightnessPercent);
    case MetricSlot::Volume:
        return st.volumeMuted ? UiLanguage::text("%1 · 静音").arg(prefix)
                              : UiLanguage::text("%1 · 音量 %2%").arg(prefix).arg(st.volumePercent);
    case MetricSlot::Network:
        return st.networkConnected ? UiLanguage::text("%1 · 网络").arg(prefix)
                                   : UiLanguage::text("%1 · 离线").arg(prefix);
    case MetricSlot::DayProgress: return UiLanguage::text("%1 · 今日进度").arg(prefix);
    case MetricSlot::DialTicks:   return UiLanguage::text("%1 · 刻度环").arg(prefix);
    case MetricSlot::None:
    default:                      return UiLanguage::text("%1 · 隐藏").arg(prefix);
    }
}

void drawSphereBackdrop(QPainter &p, const QPointF &center, qreal radius)
{
    const QRectF sphereRect(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 56));
    p.drawEllipse(sphereRect.translated(0.0, 1.8));

    QLinearGradient surface(sphereRect.topLeft(), sphereRect.bottomRight());
    surface.setColorAt(0.0, QColor(42, 46, 56, 240));
    surface.setColorAt(1.0, QColor(20, 23, 30, 248));
    p.setBrush(surface);
    p.setPen(QPen(QColor(255, 255, 255, 68), 1.25));
    p.drawEllipse(sphereRect);
}

void drawRadarDots(QPainter &p, const QPointF &center, qreal d, qreal radius)
{
    static const qreal kDemoAngles[] = {-2.35, 2.55};
    const qreal rimR = radius * 0.89;
    const qreal dotR = qMax(2.6, d * 0.050);
    for (qreal rad : kDemoAngles) {
        const QPointF pt(center.x() + std::cos(rad) * rimR, center.y() + std::sin(rad) * rimR);
        QRadialGradient glow(pt, dotR * 2.3);
        glow.setColorAt(0.0, QColor(255, 77, 109, 215));
        glow.setColorAt(1.0, QColor(255, 77, 109, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawEllipse(pt, dotR * 2.3, dotR * 2.3);
        p.setBrush(QColor("#ff4d6d"));
        p.setPen(QPen(QColor("#ffffff"), 1.0));
        p.drawEllipse(pt, dotR, dotR);
    }
}

void addSlotItems(QComboBox *combo, const QList<MetricSlot> &slotsList)
{
    for (MetricSlot s : slotsList) {
        combo->addItem(StatusOrbRenderer::metricSlotLabel(s), StatusOrbRenderer::metricSlotId(s));
    }
}

} // namespace

OrbPreviewCanvas::OrbPreviewCanvas(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("orbPreviewCanvas"));
    setMinimumHeight(240);
    setMinimumWidth(0);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void OrbPreviewCanvas::setFaceConfig(const FaceConfig &cfg)
{
    m_config = cfg;
    update();
}

void OrbPreviewCanvas::setSnapshot(const SystemStatusSnapshot &snapshot)
{
    m_liveSnapshot = snapshot;
    update();
}

void OrbPreviewCanvas::setDiameter(int diameterPx)
{
    m_diameter = qBound(42, diameterPx, 96);
    update();
}

void OrbPreviewCanvas::setStatusOrbEnabled(bool enabled)
{
    m_statusOrbEnabled = enabled;
    update();
}

void OrbPreviewCanvas::setSimulateAlerts(bool simulate)
{
    m_simulateAlerts = simulate;
    update();
}

SystemStatusSnapshot OrbPreviewCanvas::effectiveSnapshot() const
{
    if (!m_simulateAlerts) return m_liveSnapshot;

    SystemStatusSnapshot sim = m_liveSnapshot;
    const bool wantsBattery = (m_config.topArc == MetricSlot::Battery || m_config.bottomDots == MetricSlot::Battery);
    const bool wantsBright = (m_config.leftArc == MetricSlot::Brightness || m_config.rightArc == MetricSlot::Brightness);
    if (sim.batteryPresent || wantsBattery) {
        sim.batteryPresent = true;
        sim.batteryPercent = 22;
        sim.batteryPluggedIn = false;
    }
    if (sim.brightnessAvailable || wantsBright) {
        sim.brightnessAvailable = true;
        sim.brightnessPercent = 72;
    }
    sim.cpuAvailable = true;
    sim.cpuPercent = 87;
    sim.memoryAvailable = true;
    sim.memoryPercent = 89;
    sim.memoryTotalGiB = (m_liveSnapshot.memoryTotalGiB > 1.0) ? m_liveSnapshot.memoryTotalGiB : 64.0;
    sim.memoryUsedGiB = sim.memoryTotalGiB * 0.89;
    sim.diskAvailable = true;
    sim.diskPercent = 84;
    sim.diskTotalGiB = (m_liveSnapshot.diskTotalGiB > 1.0) ? m_liveSnapshot.diskTotalGiB : 460.0;
    sim.diskUsedGiB = sim.diskTotalGiB * 0.84;
    sim.volumeAvailable = true;
    sim.volumePercent = 74;
    sim.volumeMuted = false;
    sim.networkConnected = true;
    sim.signalQuality = 85;
    if (sim.networkText.isEmpty()) sim.networkText = UiLanguage::text("有线网络 (en0)");
    sim.inputPresent = true;
    sim.inputLabel = UiLanguage::text("双");
    sim.inputDescription = UiLanguage::text("简体双拼");
    sim.micActive = true;
    sim.micUsers = {UiLanguage::text("模拟麦克风")};
    sim.cameraActive = true;
    sim.cameraUsers = {UiLanguage::text("模拟摄像头")};
    sim.unreadNotifications = 2;
    sim.lastNotificationSummary = UiLanguage::text("2 条未读消息");
    return sim;
}

void OrbPreviewCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    const QRectF stage = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    QLinearGradient bg(stage.topLeft(), stage.bottomRight());
    bg.setColorAt(0.0, QColor("#0d121d"));
    bg.setColorAt(1.0, QColor("#151c2c"));
    p.setBrush(bg);
    p.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
    p.drawRoundedRect(stage, 14.0, 14.0);

    // Subtle technical grid backdrop so light & colored gauges show exact contrast
    p.save();
    p.setPen(QPen(QColor(255, 255, 255, 9), 1.0));
    for (int x = 18; x < width() - 12; x += 20)
        p.drawLine(QPointF(x, stage.top() + 6.0), QPointF(x, stage.bottom() - 6.0));
    for (int y = 18; y < height() - 12; y += 20)
        p.drawLine(QPointF(stage.left() + 6.0, y), QPointF(stage.right() - 6.0, y));
    p.restore();

    const SystemStatusSnapshot st = effectiveSnapshot();
    const QTime now = QTime::currentTime();
    const QString hh = now.toString(QStringLiteral("HH"));
    const QString mm = now.toString(QStringLiteral("mm"));
    const QString imeFlash;

    // 1. Hero 2x Magnified Orb (left-center)
    const qreal heroD = qMin(116.0, stage.height() - 56.0);
    const qreal heroR = heroD * 0.5 - 2.0;
    const QPointF heroCenter(stage.left() + stage.width() * 0.27, stage.center().y());
    drawSphereBackdrop(p, heroCenter, heroR);
    if (m_statusOrbEnabled) {
        StatusOrbRenderer::paintFace(p, heroCenter, heroD, heroR, font(), st, hh, mm, imeFlash, m_config);
        if (m_simulateAlerts && m_config.showRadarDots) {
            drawRadarDots(p, heroCenter, heroD, heroR);
        }
    } else {
        FaceConfig classic = m_config;
        classic.topArc = MetricSlot::None;
        classic.leftArc = MetricSlot::None;
        classic.rightArc = MetricSlot::None;
        classic.bottomDots = MetricSlot::None;
        classic.centerMode = CenterMode::MinimalRing;
        StatusOrbRenderer::paintFace(p, heroCenter, heroD, heroR, font(), st, hh, mm, imeFlash, classic);
    }

    // Divider line separating magnified stage from 1:1 & capsule previews
    const qreal divX = stage.left() + stage.width() * 0.54;
    p.setPen(QPen(QColor(255, 255, 255, 24), 1.0));
    p.drawLine(QPointF(divX, stage.top() + 18.0), QPointF(divX, stage.bottom() - 18.0));

    // 2. 1:1 Actual-Size Orb preview
    const qreal realD = qBound(42.0, static_cast<qreal>(m_diameter), 92.0);
    const qreal realR = realD * 0.5 - 2.2;
    const QPointF realCenter(divX + (stage.right() - divX) * 0.5, stage.top() + stage.height() * 0.28);
    drawSphereBackdrop(p, realCenter, realR);
    if (m_statusOrbEnabled) {
        StatusOrbRenderer::paintFace(p, realCenter, realD, realR, font(), st, hh, mm, imeFlash, m_config);
        if (m_simulateAlerts && m_config.showRadarDots)
            drawRadarDots(p, realCenter, realD, realR);
    } else {
        FaceConfig classic = m_config;
        classic.topArc = MetricSlot::None;
        classic.leftArc = MetricSlot::None;
        classic.rightArc = MetricSlot::None;
        classic.bottomDots = MetricSlot::None;
        classic.centerMode = CenterMode::MinimalRing;
        StatusOrbRenderer::paintFace(p, realCenter, realD, realR, font(), st, hh, mm, imeFlash, classic);
    }
    // 3. Vertical Edge Capsule preview
    const qreal capW = qMax(26, fontMetrics().horizontalAdvance(QStringLiteral("00")) + 6);
    const qreal capH = qMax(66, fontMetrics().height() * 3 + 12);
    const QPointF capCenter(divX + (stage.right() - divX) * 0.5, stage.top() + stage.height() * 0.75);
    const QRectF capRect(capCenter.x() - capW * 0.5, capCenter.y() - capH * 0.5, capW, capH);
    QLinearGradient capBg(capRect.topLeft(), capRect.bottomRight());
    capBg.setColorAt(0.0, QColor(34, 40, 52, 240));
    capBg.setColorAt(1.0, QColor(16, 20, 28, 248));
    p.setBrush(capBg);
    p.setPen(QPen(QColor(124, 200, 255, 92), 1.2));
    p.drawRoundedRect(capRect, capW * 0.5, capW * 0.5);

    if (m_statusOrbEnabled) {
        QFont cf = font();
        cf.setPixelSize(qMax(11, fontMetrics().height() - 2));
        cf.setWeight(QFont::Bold);
        p.setFont(cf);
        p.setPen(QColor("#f8fafc"));
        const qreal lineHeight = QFontMetrics(cf).height();
        p.drawText(QRectF(capRect.left(), capCenter.y() - lineHeight, capRect.width(), lineHeight), Qt::AlignCenter, hh);
        p.setPen(QColor("#cbd5e1"));
        p.drawText(QRectF(capRect.left(), capCenter.y() + 0.5, capRect.width(), lineHeight), Qt::AlignCenter, mm);
        StatusOrbRenderer::paintVerticalCapsuleBar(p, capRect, st, m_config);
        if (m_simulateAlerts && m_config.showRadarDots) {
            p.setPen(QPen(QColor("#ffffff"), 0.9));
            p.setBrush(QColor("#ff4d6d"));
            p.drawEllipse(QPointF(capRect.left() + 3.2, capCenter.y() - 12.0), 3.0, 3.0);
        }
    }

}

OrbFaceStudio::OrbFaceStudio(SystemStatusMonitor *monitor,
                             const FaceConfig &initialConfig,
                             int initialDiameter,
                             bool statusOrbEnabled,
                             QWidget *parent)
    : QWidget(parent), m_monitor(monitor)
{
    setObjectName(QStringLiteral("orbFaceStudio"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 4);
    root->setSpacing(9);

    m_canvas = new OrbPreviewCanvas(this);
    m_canvas->setDiameter(initialDiameter);
    m_canvas->setStatusOrbEnabled(statusOrbEnabled);
    if (m_monitor) m_canvas->setSnapshot(m_monitor->snapshot());
    root->addWidget(m_canvas);
    m_previewCaption = new QLabel(this);
    m_previewCaption->setObjectName(QStringLiteral("orbPreviewCaption"));
    AdaptiveUi::configureWrapLabel(m_previewCaption);
    root->addWidget(m_previewCaption);

    // Preset row + Simulate high-load/alert toggle
    auto *presetRow = new AdaptiveUi::AdaptiveFlowLayout();
    presetRow->setSpacing(6);
    auto *presetLbl = new QLabel(UiLanguage::text("快捷预设："), this);
    presetRow->addWidget(presetLbl);
    struct PresetDef { const char *id; const char *label; };
    static const PresetDef kPresets[]{
        {"auto",      "自动适配"},
        {"telemetry", "主机遥测"},
        {"watch",     "极简表盘"},
        {"minimal",   "纯净时钟"}
    };
    for (const PresetDef &pd : kPresets) {
        auto *btn = new QPushButton(UiLanguage::text(pd.label), this);
        btn->setObjectName(QStringLiteral("orbPreset_%1").arg(QString::fromLatin1(pd.id)));
        btn->setCursor(Qt::PointingHandCursor);
        AdaptiveUi::fitButton(btn);
        const QString id = QString::fromLatin1(pd.id);
        connect(btn, &QPushButton::clicked, this, [this, id] { applyPreset(id); });
        presetRow->addWidget(btn);
    }

    m_simulateCheck = new OrbSettingsCheckBox(UiLanguage::text("模拟满载与提醒态"), this);
    m_simulateCheck->setObjectName(QStringLiteral("orbPreviewSimulate"));
    m_simulateCheck->setToolTip(UiLanguage::text("预览高负载黄/红预警、未读方向雷达红点及麦克风/摄像头隐私微点"));
    connect(m_simulateCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_canvas->setSimulateAlerts(on);
        updatePreviewAndTooltip();
    });
    m_simulateCheck->setMinimumHeight(AdaptiveUi::minControlHeight(m_simulateCheck->font()));
    root->addLayout(presetRow);
    root->addWidget(m_simulateCheck);

    // Full-width pickers keep every item readable in narrow settings.
    auto *grid = new QVBoxLayout();
    grid->setSpacing(7);

    m_topCombo = new QComboBox(this);
    m_topCombo->setObjectName(QStringLiteral("orbTopArcCombo"));
    addSlotItems(m_topCombo, {MetricSlot::Auto, MetricSlot::Battery, MetricSlot::Memory,
                              MetricSlot::Cpu, MetricSlot::Disk, MetricSlot::DayProgress,
                              MetricSlot::DialTicks, MetricSlot::None});

    m_leftCombo = new QComboBox(this);
    m_leftCombo->setObjectName(QStringLiteral("orbLeftArcCombo"));
    addSlotItems(m_leftCombo, {MetricSlot::Auto, MetricSlot::Brightness, MetricSlot::Cpu,
                               MetricSlot::Memory, MetricSlot::Disk, MetricSlot::Volume,
                               MetricSlot::DayProgress, MetricSlot::None});

    m_rightCombo = new QComboBox(this);
    m_rightCombo->setObjectName(QStringLiteral("orbRightArcCombo"));
    addSlotItems(m_rightCombo, {MetricSlot::Auto, MetricSlot::Volume, MetricSlot::Brightness,
                                MetricSlot::Cpu, MetricSlot::Memory, MetricSlot::Disk,
                                MetricSlot::None});

    m_bottomCombo = new QComboBox(this);
    m_bottomCombo->setObjectName(QStringLiteral("orbBottomDotsCombo"));
    addSlotItems(m_bottomCombo, {MetricSlot::Auto, MetricSlot::Network, MetricSlot::Battery,
                                 MetricSlot::Memory, MetricSlot::Cpu, MetricSlot::None});

    m_centerCombo = new QComboBox(this);
    m_centerCombo->setObjectName(QStringLiteral("orbCenterModeCombo"));
    static const struct { CenterMode mode; const char *title; } centerOptions[] = {
        {CenterMode::Clock24H, "时钟与输入法"},
        {CenterMode::Clock24HNoIme, "24 小时时钟"},
        {CenterMode::ClockSingle, "时钟与日期"},
        {CenterMode::ImeAlways, "输入法徽标"},
        {CenterMode::CpuMemory, "CPU / RAM"},
        {CenterMode::MinimalRing, "经典双光环"}
    };
    for (const auto &option : centerOptions) {
        m_centerCombo->addItem(UiLanguage::text(option.title), StatusOrbRenderer::centerModeId(option.mode));
        m_centerCombo->setItemData(m_centerCombo->count() - 1, StatusOrbRenderer::centerModeLabel(option.mode),
                                   Qt::ToolTipRole);
    }

    m_themeCombo = new QComboBox(this);
    m_themeCombo->setObjectName(QStringLiteral("orbThemeCombo"));
    for (AccentTheme t : {AccentTheme::Obsidian, AccentTheme::Emerald, AccentTheme::Ocean, AccentTheme::Amber}) {
        m_themeCombo->addItem(StatusOrbRenderer::accentThemeLabel(t), StatusOrbRenderer::accentThemeId(t));
    }

    auto addPicker = [&](const QString &caption, QComboBox *combo) {
        AdaptiveUi::fitComboBox(combo);
        auto *label = new QLabel(caption, this);
        AdaptiveUi::configureWrapLabel(label);
        label->setBuddy(combo);
        grid->addWidget(label);
        grid->addWidget(combo);
    };
    addPicker(UiLanguage::text("顶部内弧"), m_topCombo);
    addPicker(UiLanguage::text("中央显示"), m_centerCombo);
    addPicker(UiLanguage::text("左侧外弧"), m_leftCombo);
    addPicker(UiLanguage::text("右侧外弧"), m_rightCombo);
    addPicker(UiLanguage::text("底部五点"), m_bottomCombo);
    addPicker(UiLanguage::text("表盘配色"), m_themeCombo);
    root->addLayout(grid);

    // Indicator toggles
    auto *checksRow = new QVBoxLayout();
    checksRow->setSpacing(14);
    m_privacyCheck = new OrbSettingsCheckBox(UiLanguage::text("显示麦克风 / 摄像头隐私微点"), this);
    m_privacyCheck->setObjectName(QStringLiteral("orbPrivacyCheck"));
    m_radarCheck = new OrbSettingsCheckBox(UiLanguage::text("显示未读消息方向雷达红点"), this);
    m_radarCheck->setObjectName(QStringLiteral("orbRadarCheck"));
    checksRow->addWidget(m_privacyCheck);
    checksRow->addWidget(m_radarCheck);
    for (auto *check : {m_privacyCheck, m_radarCheck})
        check->setMinimumHeight(AdaptiveUi::minControlHeight(check->font()));
    root->addLayout(checksRow);

    // Live tooltip preview readout
    m_tooltipPreview = new QLabel(this);
    m_tooltipPreview->setObjectName(QStringLiteral("orbTooltipPreview"));
    AdaptiveUi::configureWrapLabel(m_tooltipPreview);
    m_tooltipPreview->setTextFormat(Qt::PlainText);
    m_tooltipPreview->setStyleSheet(QStringLiteral(
        "QLabel#orbTooltipPreview { background:rgba(128,128,128,24); border-radius:8px;"
        "  padding:6px 10px; }"));
    root->addWidget(m_tooltipPreview);

    auto wireCombo = [this](QComboBox *c) {
        connect(c, &QComboBox::currentIndexChanged, this, [this](int) {
            if (m_updatingUi) return;
            updatePreviewAndTooltip();
            emit configChanged(config());
        });
    };
    for (QComboBox *c : {m_topCombo, m_leftCombo, m_rightCombo, m_bottomCombo, m_centerCombo, m_themeCombo})
        wireCombo(c);
    for (QCheckBox *cb : {m_privacyCheck, m_radarCheck}) {
        connect(cb, &QCheckBox::toggled, this, [this](bool) {
            if (m_updatingUi) return;
            updatePreviewAndTooltip();
            emit configChanged(config());
        });
    }

    if (m_monitor) {
        m_monitorConnection = connect(m_monitor, &SystemStatusMonitor::statusChanged, this, [this](const SystemStatusSnapshot &st) {
            m_canvas->setSnapshot(st);
            updatePreviewAndTooltip();
        });
    }
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
        m_liveTimer = new QTimer(this);
        m_liveTimer->setInterval(1500);
        connect(m_liveTimer, &QTimer::timeout, this, [this] {
            if (m_monitor) m_monitor->refreshTelemetry();
            m_canvas->update();
            updatePreviewAndTooltip();
        });
        m_liveTimer->start();
    }

    setConfig(initialConfig);
}

FaceConfig OrbFaceStudio::config() const
{
    FaceConfig cfg;
    cfg.topArc = StatusOrbRenderer::metricSlotFromId(m_topCombo->currentData().toString(), MetricSlot::Auto);
    cfg.leftArc = StatusOrbRenderer::metricSlotFromId(m_leftCombo->currentData().toString(), MetricSlot::Auto);
    cfg.rightArc = StatusOrbRenderer::metricSlotFromId(m_rightCombo->currentData().toString(), MetricSlot::Auto);
    cfg.bottomDots = StatusOrbRenderer::metricSlotFromId(m_bottomCombo->currentData().toString(), MetricSlot::Auto);
    cfg.centerMode = StatusOrbRenderer::centerModeFromId(m_centerCombo->currentData().toString(), CenterMode::Clock24H);
    cfg.accentTheme = StatusOrbRenderer::accentThemeFromId(m_themeCombo->currentData().toString(), AccentTheme::Obsidian);
    cfg.showPrivacyDots = m_privacyCheck->isChecked();
    cfg.showRadarDots = m_radarCheck->isChecked();
    return cfg;
}

void OrbFaceStudio::stopLivePreview()
{
    if (m_liveTimer) m_liveTimer->stop();
    disconnect(m_monitorConnection);
    m_monitorConnection = {};
}

void OrbFaceStudio::setConfig(const FaceConfig &cfg)
{
    syncUiFromConfig(cfg);
    updatePreviewAndTooltip();
}

void OrbFaceStudio::resetDefaults()
{
    setConfig(FaceConfig{});
    emit configChanged(config());
}

void OrbFaceStudio::setDiameter(int diameterPx)
{
    m_canvas->setDiameter(diameterPx);
    updatePreviewAndTooltip();
}

void OrbFaceStudio::setStatusOrbEnabled(bool enabled)
{
    m_canvas->setStatusOrbEnabled(enabled);
    updatePreviewAndTooltip();
}

void OrbFaceStudio::setSimulateAlerts(bool simulate)
{
    m_simulateCheck->setChecked(simulate);
}

void OrbFaceStudio::syncUiFromConfig(const FaceConfig &cfg)
{
    m_updatingUi = true;
    auto pick = [](QComboBox *c, const QString &id) {
        const QSignalBlocker b(c);
        const int idx = c->findData(id);
        if (idx >= 0) c->setCurrentIndex(idx);
    };
    pick(m_topCombo, StatusOrbRenderer::metricSlotId(cfg.topArc));
    pick(m_leftCombo, StatusOrbRenderer::metricSlotId(cfg.leftArc));
    pick(m_rightCombo, StatusOrbRenderer::metricSlotId(cfg.rightArc));
    pick(m_bottomCombo, StatusOrbRenderer::metricSlotId(cfg.bottomDots));
    pick(m_centerCombo, StatusOrbRenderer::centerModeId(cfg.centerMode));
    pick(m_themeCombo, StatusOrbRenderer::accentThemeId(cfg.accentTheme));
    {
        const QSignalBlocker b1(m_privacyCheck);
        m_privacyCheck->setChecked(cfg.showPrivacyDots);
    }
    {
        const QSignalBlocker b2(m_radarCheck);
        m_radarCheck->setChecked(cfg.showRadarDots);
    }
    m_updatingUi = false;
}

void OrbFaceStudio::applyPreset(const QString &presetId)
{
    setConfig(StatusOrbRenderer::presetConfig(presetId));
    emit configChanged(config());
}

void OrbFaceStudio::updatePreviewAndTooltip()
{
    const FaceConfig cfg = config();
    m_centerCombo->setToolTip(m_centerCombo->currentData(Qt::ToolTipRole).toString());
    m_canvas->setFaceConfig(cfg);
    const auto snapshot = m_canvas->effectiveSnapshot();
    m_previewCaption->setText(UiLanguage::text("放大预览 · 1:1 实际大小（%5 px） · 边缘胶囊\n%1 · %2 · %3 · %4")
        .arg(shortSlotCaption(UiLanguage::text("顶"), StatusOrbRenderer::resolveTopMetric(snapshot, cfg.topArc), snapshot),
             shortSlotCaption(UiLanguage::text("左"), StatusOrbRenderer::resolveLeftMetric(snapshot, cfg.leftArc), snapshot),
             shortSlotCaption(UiLanguage::text("右"), StatusOrbRenderer::resolveRightMetric(snapshot, cfg.rightArc), snapshot),
             shortSlotCaption(UiLanguage::text("底"), StatusOrbRenderer::resolveBottomMetric(snapshot, cfg.bottomDots), snapshot))
        .arg(m_canvas->diameter()));
    if (!m_canvas->statusOrbEnabled())
        m_previewCaption->setText(UiLanguage::text("经典圆环模式 · 1:1 实际大小（%1 px） · 边缘胶囊").arg(m_canvas->diameter()));
    const QString tip = StatusOrbRenderer::buildTooltip(snapshot, cfg);
    m_tooltipPreview->setText(UiLanguage::text("悬停提示预览：%1").arg(tip));
}
