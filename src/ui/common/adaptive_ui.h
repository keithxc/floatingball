#pragma once

#include <QWidget>
#include <memory>

class QAbstractButton;
class QComboBox;
class QFont;
class QFontMetricsF;
class QLabel;

namespace AdaptiveUi {

int minControlHeight(const QFont &font, int extraPad = 8);
QString elidedDataText(const QFontMetricsF &metrics, const QString &source, int availableWidth);
void fitButton(QAbstractButton *button);
void fitComboBox(QComboBox *combo);
void configureWrapLabel(QLabel *label, int maxLines = 2);
void configureElidedDataLabel(QLabel *label, const QString &fullText);

// Larger priority stays visible first; equal priorities preserve insertion order.
class AdaptiveOverflowBar final : public QWidget
{
public:
    explicit AdaptiveOverflowBar(QWidget *parent = nullptr, const QString &moreActionsText = {});
    ~AdaptiveOverflowBar() override;
    void addButton(QAbstractButton *button, int priority = 0);
    // Reliable even when the original button is already hidden by overflow.
    void setButtonVisible(QAbstractButton *button, bool visible);
    void setSpacing(int spacing);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
    void schedule();
    void refresh();
};

} // namespace AdaptiveUi
