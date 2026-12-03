#pragma once

#include <QChar>
#include <QObject>
#include <QString>
#include <QVector>

class QProcess;
class QTimer;

namespace dl {

struct LogEntry {
    QString timestamp;
    QString pid;
    QString tid;
    QChar level = QLatin1Char('I');
    QString tag;
    QString message;
    QString rawLine;
};

class LogcatStreamer : public QObject {
    Q_OBJECT
public:
    static constexpr int kBatchIntervalMs = 80;
    static constexpr int kMaxPendingBatch = 2000;
    static constexpr int kDropCountOnOverflow = 500;

    explicit LogcatStreamer(QObject* parent = nullptr);
    ~LogcatStreamer() override;

    void setAdbPath(const QString& path) { m_adbPath = path; }
    void start(const QString& serial);
    void stop();
    bool isRunning() const { return m_process != nullptr; }

    static int levelWeight(QChar level);
    static LogEntry parseThreadtimeLine(const QString& line);

signals:
    void entriesBatchReady(const QVector<dl::LogEntry>& entries);
    void streamError(const QString& error);
    void streamStopped();

private slots:
    void onReadyRead();
    void flushBatch();

private:
    QString m_adbPath;
    QString m_serial;
    QProcess* m_process = nullptr;
    QTimer* m_batchTimer = nullptr;
    QByteArray m_lineBuffer;
    QVector<LogEntry> m_pendingBatch;
};

} // namespace dl
