#pragma once

#include <QLayout>
#include <QList>

namespace AdaptiveUi {

// Owns layout items, like QLayout; widgets remain owned by their QWidget parent.
class AdaptiveFlowLayout final : public QLayout
{
public:
    explicit AdaptiveFlowLayout(QWidget *parent = nullptr, int spacing = 6);
    ~AdaptiveFlowLayout() override;
    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

private:
    int arrange(const QRect &rect, bool apply) const;
    QList<QLayoutItem *> m_items;
};

} // namespace AdaptiveUi
