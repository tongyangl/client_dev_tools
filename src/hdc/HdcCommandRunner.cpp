#include "hdc/HdcCommandRunner.h"

#include <QProcess>
#include <QTimer>

#include <memory>

namespace dl {

HdcCommandRunner::HdcCommandRunner(QObject* parent) : QObject(parent) {}

void HdcCommandRunner::runForTarget(const QString& target, const QStringList& args,
                                    int timeoutMs, Callback callback) {
    QStringList fullArgs;
    if (!target.isEmpty()) {
        fullArgs << QStringLiteral("-t") << target;
    }
    fullArgs << args;
    runAsync(fullArgs, timeoutMs, std::move(callback));
}

void HdcCommandRunner::runAsync(const QStringList& args, int timeoutMs, Callback callback) {
    if (m_hdcPath.isEmpty()) {
        if (callback) {
            HdcCommandResult res;
            res.failedToStart = true;
            res.errorString = QStringLiteral("未配置 hdc 路径");
            callback(res);
        }
        return;
    }

    auto* proc = new QProcess(this);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);

    auto completed = std::make_shared<bool>(false);
    auto cb = std::make_shared<Callback>(std::move(callback));

    auto finishOnce = [proc, timer, completed, cb](HdcCommandResult res) {
        if (*completed) return;
        *completed = true;
        timer->stop();
        if (*cb) {
            (*cb)(res);
        }
        proc->deleteLater();
    };

    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [proc, finishOnce](int exitCode, QProcess::ExitStatus exitStatus) {
                HdcCommandResult res;
                res.exitCode = exitCode;
                res.stdoutData = proc->readAllStandardOutput();
                res.stderrData = proc->readAllStandardError();
                res.success = (exitStatus == QProcess::NormalExit && exitCode == 0);
                if (!res.success && res.errorString.isEmpty()) {
                    res.errorString = res.stderrText().trimmed();
                }
                finishOnce(std::move(res));
            });

    connect(proc, &QProcess::errorOccurred, this,
            [proc, finishOnce](QProcess::ProcessError err) {
                if (err == QProcess::FailedToStart) {
                    HdcCommandResult res;
                    res.failedToStart = true;
                    res.errorString = proc->errorString();
                    finishOnce(std::move(res));
                }
            });

    connect(timer, &QTimer::timeout, this, [proc, timeoutMs, finishOnce]() {
        HdcCommandResult res;
        res.timedOut = true;
        res.stdoutData = proc->readAllStandardOutput();
        res.stderrData = proc->readAllStandardError();
        res.errorString = QStringLiteral("HDC 命令超时（%1 ms）").arg(timeoutMs);
        proc->kill();
        finishOnce(std::move(res));
    });

    if (timeoutMs > 0) {
        timer->start(timeoutMs);
    }
    proc->start(m_hdcPath, args);
}

} // namespace dl
