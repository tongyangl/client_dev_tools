#pragma once

#include "adb/LogcatStreamer.h"

#include <QObject>
#include <QString>
#include <QVector>

class QProcess;
class QTimer;

namespace dl {

class HilogStreamer : public QObject {
    Q_OBJECT
public:
    static constexpr int kBatchIntervalMs = 80;
    static constexpr int kMaxPendingBatch = 2000;
    static constexpr int kDropCountOnOverflow = 500;

    explicit HilogStreamer(QObject* parent = nullptr);
    ~HilogStreamer() override;

    void setHdcPath(const QString& path) { m_hdcPath = path; }
    void start(const QString& target);
    void stop();
    bool isRunning() const { return m_process != nullptr; }

    static LogEntry parseHilogLine(const QString& line);

signals:
    void entriesBatchReady(const QVector<dl::LogEntry>& entries);
    void streamError(const QString& error);
    void streamStopped();

private slots:
    void onReadyRead();
    void flushBatch();

private:
    QString m_hdcPath;
    QProcess* m_process = nullptr;
    QTimer* m_batchTimer = nullptr;
    QByteArray m_lineBuffer;
    QVector<LogEntry> m_pendingBatch;
};

} // namespace dl
