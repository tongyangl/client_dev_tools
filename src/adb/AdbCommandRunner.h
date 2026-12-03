#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace dl {

struct AdbCommandResult {
    bool success = false;
    int exitCode = -1;
    bool timedOut = false;
    bool failedToStart = false;
    QByteArray stdoutData;
    QByteArray stderrData;
    QString errorString;

    QString stdoutText() const { return QString::fromUtf8(stdoutData); }
    QString stderrText() const { return QString::fromUtf8(stderrData); }
};

class AdbCommandRunner : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const AdbCommandResult&)>;

    explicit AdbCommandRunner(QObject* parent = nullptr);

    void setAdbPath(const QString& path) { m_adbPath = path; }
    QString adbPath() const { return m_adbPath; }

    void runAsync(const QStringList& args, int timeoutMs, Callback callback);
    void runForDevice(const QString& serial, const QStringList& args, int timeoutMs, Callback callback);

private:
    QString m_adbPath;
};

} // namespace dl
