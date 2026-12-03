#pragma once

#include "adb/LogcatStreamer.h"

#include <QObject>
#include <QString>
#include <QVector>

class QProcess;
class QTimer;

namespace dl {

class IosSyslogStreamer : public QObject {
    Q_OBJECT
public:
    static constexpr int kBatchIntervalMs = 80;
    static constexpr int kBatchFlushCount = 200;

    explicit IosSyslogStreamer(QObject* parent = nullptr);
    ~IosSyslogStreamer() override;

    void setTools(const QString& simctlPath, const QString& syslogToolPath);
    void start(const QString& udid, bool isSimulator);
    void stop();
    bool isRunning() const { return m_process != nullptr; }

    static LogEntry parseSyslogLine(const QString& line);

signals:
    void entriesBatchReady(const QVector<dl::LogEntry>& entries);
    void streamError(const QString& error);
    void streamStopped();

private slots:
    void onReadyRead();
    void flushBatch();

private:
    QString m_simctlPath;
    QString m_syslogToolPath;
    QProcess* m_process = nullptr;
    QTimer* m_batchTimer = nullptr;
    QByteArray m_lineBuffer;
    QVector<LogEntry> m_pendingBatch;
};

} // namespace dl
