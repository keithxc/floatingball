#include "multiscreen-fixture.h"
#include <QGuiApplication>
#include <QtGlobal>

QList<QPlatformScreen *> SimulatedScreen::virtualSiblings() const
{
    QList<QPlatformScreen *> result;
    for (QScreen *s : QGuiApplication::screens()) result.append(s->handle());
    return result;
}

MultiScreenFixture::MultiScreenFixture() : m_originalPrimary(QGuiApplication::primaryScreen())
{
    // Never inject fake outputs into a native desktop session.
    if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
        qFatal("mixed-DPI tests require QT_QPA_PLATFORM=offscreen");
}

MultiScreenFixture::~MultiScreenFixture()
{
    if (m_originalPrimary) QWindowSystemInterface::handlePrimaryScreenChanged(m_originalPrimary->handle());
    while (!outputs.isEmpty()) remove(outputs.last());
}

SimulatedScreen *MultiScreenFixture::add(QString name, QRect nativeGeometry, qreal dpr, int reservedTop)
{
    auto *s = new SimulatedScreen(std::move(name), nativeGeometry, dpr, reservedTop);
    outputs.append(s);
    QWindowSystemInterface::handleScreenAdded(s, outputs.size() == 1);
    return s;
}

void MultiScreenFixture::remove(SimulatedScreen *s)
{
    if (!outputs.removeOne(s)) return;
    QWindowSystemInterface::handleScreenRemoved(s);
}
