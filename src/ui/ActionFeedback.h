#pragma once

#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QThread>

#include <functional>

class QTimer;
class QWidget;

namespace dl {

class BusyButton : public QPushButton {
    Q_OBJECT
public:
    explicit BusyButton(const QString& text = {}, QWidget* parent = nullptr);
    ~BusyButton() override;

    void setBusy(bool busy, const QString& busyText = {});
    bool isBusy() const { return m_busy; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_busy = false;
    int m_angleDeg = 0;
    QString m_idleText;
    QIcon m_idleIcon;
    QTimer* m_spinTimer = nullptr;
};

void showActionError(QWidget* parent, const QString& title, const QString& detail);

template <typename WorkFn, typename DoneFn>
void runActionInBackground(QObject* context, WorkFn&& work, DoneFn&& onDone) {
    using ResultType = decltype(work());
    QThread* thread = QThread::create([work = std::forward<WorkFn>(work),
                                       onDone = std::forward<DoneFn>(onDone),
                                       ctx = QPointer<QObject>(context)]() mutable {
        ResultType result = work();
        if (!ctx) return;
        QMetaObject::invokeMethod(
            ctx.data(),
            [onDone = std::move(onDone), result = std::move(result)]() mutable {
                onDone(std::move(result));
            },
            Qt::QueuedConnection);
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

} // namespace dl
