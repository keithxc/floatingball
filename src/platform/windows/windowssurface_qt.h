#pragma once
#include <QPoint>
#include <functional>

class QObject;
class QWidget;

namespace WindowsNative {
void configureSurface(QWidget *widget, bool activateOnShow);
bool setAcrylicBackdrop(QWidget *widget, bool enabled);
void *installGlobalPointerDownMonitor(QObject *owner, std::function<void(const QPoint &globalPos)> callback);
void removeGlobalPointerDownMonitor(void *token);
} // namespace WindowsNative
