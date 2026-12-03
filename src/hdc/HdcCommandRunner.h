#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace dl {

struct HdcCommandResult {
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

class HdcCommandRunner : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const HdcCommandResult&)>;

    explicit HdcCommandRunner(QObject* parent = nullptr);

    void setHdcPath(const QString& path) { m_hdcPath = path; }
    QString hdcPath() const { return m_hdcPath; }

    void runAsync(const QStringList& args, int timeoutMs, Callback callback);
    void runForTarget(const QString& target, const QStringList& args, int timeoutMs, Callback callback);

private:
    QString m_hdcPath;
};

} // namespace dl
