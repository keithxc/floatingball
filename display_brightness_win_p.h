#pragma once

#include <QList>
#include <QString>
#include <QVector>

namespace DisplayBrightnessWin {
struct WmiPanel {
    QString instance;
    QString devicePath;
    int percent = -1;
    QVector<int> levels;
    bool writable = false;
};
// Paths are normalized PnP instance IDs, shared by DisplayConfig and WMI.
QString normalizedDevicePath(QString path);
QList<WmiPanel> queryWmiPanels();
void setWmiPanel(const QString &instance, int percent);
} // namespace DisplayBrightnessWin
