#include "adb/AdbCommandRunner.h"

#include <QProcess>
#include <QTimer>

#include <memory>

namespace dl {

AdbCommandRunner::AdbCommandRunner(QObject* parent) : QObject(parent) {}

void AdbCommandRunner::runForDevice(const QString& serial, const QStringList& args,
                                    int timeoutMs, Callback callback) {
    QStringList fullArgs;
    if (!serial.isEmpty()) {
        fullArgs << QStringLiteral("-s") << serial;
    }
    fullArgs << args;
    runAsync(fullArgs, timeoutMs, std::move(callback));
}

void AdbCommandRunner::runAsync(const QStringList& args, int timeoutMs, Callback callback) {
    if (m_adbPath.isEmpty()) {
        if (callback) {
            AdbCommandResult res;
            res.failedToStart = true;
            res.errorString = QStringLiteral("未配置 adb 路径");
            callback(res);
        }
        return;
    }

    auto* proc = new QProcess(this);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);

    auto completed = std::make_shared<bool>(false);
    auto cb = std::make_shared<Callback>(std::move(callback));

    auto finishOnce = [proc, timer, completed, cb](AdbCommandResult res) {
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
                AdbCommandResult res;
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
                    AdbCommandResult res;
                    res.failedToStart = true;
                    res.errorString = proc->errorString();
                    finishOnce(std::move(res));
                }
            });

    connect(timer, &QTimer::timeout, this, [proc, timeoutMs, finishOnce]() {
        AdbCommandResult res;
        res.timedOut = true;
        res.stdoutData = proc->readAllStandardOutput();
        res.stderrData = proc->readAllStandardError();
        res.errorString = QStringLiteral("ADB 命令超时（%1 ms）").arg(timeoutMs);
        proc->kill();
        finishOnce(std::move(res));
    });

    if (timeoutMs > 0) {
        timer->start(timeoutMs);
    }
    proc->start(m_adbPath, args);
}

} // namespace dl
