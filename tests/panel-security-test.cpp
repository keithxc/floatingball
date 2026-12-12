#include <QApplication>
#include <cstdio>
#include "floatingwindow_menu_p.h"
#include "panelbackdrop.h"

#include <QDynamicPropertyChangeEvent>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <thread>

namespace {
class CloseOnProperty final : public QObject {
public:
    QByteArray propertyName;
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::DynamicPropertyChange ||
            static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() != propertyName)
            return false;
        delete watched;
        return true;
    }
};
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    int failures = 0;
    auto check = [&](bool ok, const char *description) {
        if (!ok) {
            std::fprintf(stderr, "FAIL %s\n", description);
            ++failures;
        }
    };
    using FloatingWindow::Detail::execLayerMenu;

    QMenu menu;
    QAction *action = menu.addAction(QStringLiteral("Select"));
    check(execLayerMenu(&menu, [&] { menu.show(); menu.hide(); }) == nullptr,
          "popup dismissed during presentation returns immediately");
    check(execLayerMenu(&menu, [&] {
        menu.show();
        QTimer::singleShot(0, action, &QAction::trigger);
    }) == action, "popup retains an action selected inside the nested event loop");
    auto *temporary = new QMenu;
    check(execLayerMenu(temporary, [&] { delete temporary; }) == nullptr,
          "popup destroyed during presentation releases the modal caller");

    for (const char *name : {"panelBackdropBlurEnabled", "panelBackdropBlurActive",
                             "panelBackdropBlurStatus"}) {
        QPointer<QWidget> widget = new QWidget;
        CloseOnProperty listener;
        listener.propertyName = name;
        widget->installEventFilter(&listener);
        PanelBackdrop::setEnabled(widget, false);
        check(widget.isNull(), "native blur handles owner teardown during a property notification");
    }

    QWidget widget;
    bool accepted = true;
    std::thread worker([&] { accepted = PanelBackdrop::setEnabled(&widget, true); });
    worker.join();
    check(!accepted && !widget.property("panelBackdropBlurEnabled").isValid(),
          "off-thread backdrop requests leave widgets on the GUI thread untouched");
    return failures ? 1 : 0;
}
