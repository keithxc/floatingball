#pragma once
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QMetaObject>
#include <memory>
#include <utility>

namespace SystemStatusMac::Private {
// Construct on the receiver thread. Workers own the dispatcher, never the receiver.
// Its last owner schedules deletion on its affinity thread (including cancellation).
class Delivery : public std::enable_shared_from_this<Delivery> {
    std::shared_ptr<QObject> dispatcher;
    QPointer<QObject> receiver;
public:
    explicit Delivery(QObject *context)
        : dispatcher(new QObject, [](QObject *o) { o->deleteLater(); }), receiver(context)
    {
        Q_ASSERT(!context || context->thread() == QThread::currentThread());
    }
    template<class F> void post(F fn) {
        auto self = shared_from_this();
        QMetaObject::invokeMethod(dispatcher.get(), [self, fn = std::move(fn)]() mutable {
            if (self->receiver) fn(self->receiver.data());
        }, Qt::QueuedConnection);
    }
};
}
