#pragma once

#include "uiicons.h"
#include <QColor>
#include <QLayout>
#include <QList>
#include <QPoint>
#include <QPointer>
#include <QScrollArea>
#include <QToolButton>
#include <QWidget>

class QLabel;
class QLineEdit;

namespace AppLauncherChrome {

class LauncherDragBar final : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;

private:
    QPoint m_offset;
};

// Smooth anti-aliased search capsule with vector Lucide search glyph and focus highlight.
class SmoothSearchBar final : public QWidget
{
public:
    explicit SmoothSearchBar(QWidget *parent = nullptr);
    void watchEdit(QLineEdit *edit);

protected:
    bool eventFilter(QObject *watched, QEvent *e) override;
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    QPointer<QLineEdit> m_edit;
};

class VectorIconGlyph final : public QWidget
{
public:
    VectorIconGlyph(FloatingIcons::Icon icon, const QColor &color, int px, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    FloatingIcons::Icon m_icon;
    QColor m_color;
};

// Compact smooth anti-aliased category capsule pill with Lucide category icon.
class SmoothCategoryPill final : public QToolButton
{
public:
    explicit SmoothCategoryPill(FloatingIcons::Icon icon, QWidget *parent = nullptr);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    FloatingIcons::Icon m_icon;
};

// Compact scroll area so footer stays pinned at normal sizes while allowing outer scroll at 1.5x font.
class LauncherListScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;
    QSize sizeHint() const override;
};

// Compact 4-column uniform mini-grid for the top Pinned Favorites section.
class UniformMiniGridLayout final : public QLayout
{
public:
    explicit UniformMiniGridLayout(QWidget *parent = nullptr, int gap = 5);
    ~UniformMiniGridLayout() override;

    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int i) const override;
    QLayoutItem *takeAt(int i) override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize minimumSize() const override;
    QSize sizeHint() const override;
    void setGeometry(const QRect &rect) override;

private:
    int arrange(const QRect &rect, bool apply) const;
    int m_gap = 5;
    QList<QLayoutItem *> m_items;
};

void clearLayout(QLayout *layout);
QLabel *makeSectionHeader(const QString &text, QWidget *parent, bool accentTeal = false);

} // namespace AppLauncherChrome
