#pragma once

#include <QString>
#include <QRectF>

class QWidget;
class QLayout;
class QFont;

namespace AdaptiveGuard {
struct Audit {
    QString context;
    int checks = 0;
    int failures = 0;
    int panels = 0;
    int texts = 0;
    int lines = 0;
    int clipChecks = 0;
    int siblingPairs = 0;
    int scrollChecks = 0;
    int paints = 0;
    int accessibleControls = 0;
    int keyboardVisits = 0;
    void require(bool ok, const QString &message);
    void panel(QWidget *root, int requestedWidth, const QString &name,
               const QString &screenshots = {});
    void accessibility(QWidget *root);
    void text(QWidget *widget, QString value, QRectF rect, int flags);
    void text(QWidget *widget, QString value, QRectF rect, int flags, const QFont &font);
    void clips(QWidget *widget, const QRectF &paintRect);
    void siblings(QLayout *layout);
};
void settle();
// Data fixtures only; locale and application font are configured by the driver.
QString sample(const QString &locale);
}
