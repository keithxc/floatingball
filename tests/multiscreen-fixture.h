#pragma once

#include <QList>
#include <QImage>
#include <utility>
#include <QRect>
#include <QScreen>
#include <QString>
#include <qpa/qplatformscreen.h>
#include <qpa/qwindowsysteminterface.h>

// Real QScreens registered through Qt's QPA entry points. Unlike resizing a ball
// on the single offscreen output, this exercises Qt's native-to-logical size
// conversion, DPR, screenAt(), screenAdded/Removed and window screen migration.
// Must only be instantiated by the offscreen test executable.
class SimulatedScreen final : public QPlatformScreen
{
public:
    SimulatedScreen(QString name, QRect nativeGeometry, qreal dpr, int reservedTop = 0)
        : m_name(std::move(name)), m_geometry(nativeGeometry), m_dpr(dpr), m_top(reservedTop) {}
    QRect geometry() const override { return m_geometry; }
    QRect availableGeometry() const override { return m_geometry.adjusted(0, m_top, 0, 0); }
    int depth() const override { return 32; }
    QImage::Format format() const override { return QImage::Format_ARGB32_Premultiplied; }
    QString name() const override { return m_name; }
    QDpi logicalDpi() const override { return QDpi(96 * m_dpr, 96 * m_dpr); }
    QDpi logicalBaseDpi() const override { return QDpi(96, 96); }
    QList<QPlatformScreen *> virtualSiblings() const override;
    void change(QRect nativeGeometry, int reservedTop)
    {
        m_geometry = nativeGeometry;
        m_top = reservedTop;
        QWindowSystemInterface::handleScreenGeometryChange(screen(), geometry(), availableGeometry());
    }
private:
    QString m_name;
    QRect m_geometry;
    qreal m_dpr;
    int m_top;
};

class MultiScreenFixture
{
public:
    MultiScreenFixture();
    ~MultiScreenFixture();
    SimulatedScreen *add(QString name, QRect nativeGeometry, qreal dpr, int reservedTop = 0);
    void remove(SimulatedScreen *screen);
    QList<SimulatedScreen *> outputs;
private:
    QScreen *m_originalPrimary;
};
