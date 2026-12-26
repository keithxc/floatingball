#pragma once
#include <functional>

class QAction;
class QMenu;

namespace FloatingWindow::Detail {
QAction *execLayerMenu(QMenu *menu, const std::function<void()> &present);
}
