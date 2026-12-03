#include "adb/LogcatStreamer.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

namespace dl {

LogcatStreamer::LogcatStreamer(QObject* parent)
    : QObject(parent),
      m_batchTimer(new QTimer(this)) {
    m_batchTimer->setInterval(kBatchIntervalMs);
    connect(m_batchTimer, &QTimer::timeout, this, &LogcatStreamer::flushBatch);
}

LogcatStreamer::~LogcatStreamer() {
    stop();
}

int LogcatStreamer::levelWeight(QChar level) {
    switch (level.toUpper().toLatin1()) {
    case 'V': return 0;
    case 'D': return 1;
    case 'I': return 2;
    case 'W': return 3;
    case 'E': return 4;
    case 'F': return 5;
    case 'A': return 6;
    default: return 2;
    }
}

LogEntry LogcatStreamer::parseThreadtimeLine(const QString& line) {
    LogEntry entry;
    entry.rawLine = line;
    entry.level = QLatin1Char('I');

    static const QRegularExpression re(QStringLiteral(
        R"(^(\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3})\s+(\d+)\s+(\d+)\s+([VDIWEFA])\s+([^:]+?)\s*:\s?(.*)$)"));
    const auto m = re.match(line);
    if (m.hasMatch()) {
        entry.timestamp = m.captured(1);
        entry.pid = m.captured(2);
        entry.tid = m.captured(3);
        entry.level = m.captured(4).at(0);
        entry.tag = m.captured(5).trimmed();
        entry.message = m.captured(6);
    } else {
        entry.message = line;
    }
    return entry;
}

void LogcatStreamer::start(const QString& serial) {
    stop();
    if (m_adbPath.isEmpty() || serial.isEmpty()) {
        emit streamError(QStringLiteral("无法启动 Logcat：缺少 adb 路径或设备序列号"));
        return;
    }

    m_serial = serial;
    m_lineBuffer.clear();
    m_pendingBatch.clear();

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &LogcatStreamer::onReadyRead);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            emit streamError(QStringLiteral("无法启动 adb logcat 进程"));
            stop();
        }
    });
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
                flushBatch();
                if (m_process) {
                    m_process->deleteLater();
                    m_process = nullptr;
                }
                m_batchTimer->stop();
                emit streamStopped();
            });

    m_process->start(m_adbPath, {QStringLiteral("-s"), serial, QStringLiteral("logcat"),
                                 QStringLiteral("-v"), QStringLiteral("threadtime"),
                                 QStringLiteral("-T"), QStringLiteral("200")});
    if (!m_process->waitForStarted(3000)) {
        emit streamError(QStringLiteral("启动 adb logcat 超时"));
        stop();
        return;
    }
    m_batchTimer->start();
}

void LogcatStreamer::stop() {
    m_batchTimer->stop();
    flushBatch();
    if (m_process) {
        QProcess* proc = m_process;
        m_process = nullptr;
        proc->disconnect(this);
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            if (!proc->waitForFinished(800)) {
                proc->kill();
                proc->waitForFinished(300);
            }
        }
        proc->deleteLater();
    }
    m_lineBuffer.clear();
}

void LogcatStreamer::onReadyRead() {
    if (!m_process) return;
    m_lineBuffer.append(m_process->readAllStandardOutput());

    qsizetype nl = -1;
    while ((nl = m_lineBuffer.indexOf('\n')) >= 0) {
        QByteArray raw = m_lineBuffer.left(nl);
        m_lineBuffer.remove(0, nl + 1);
        if (raw.endsWith('\r')) {
            raw.chop(1);
        }
        const QString line = QString::fromUtf8(raw);
        if (line.isEmpty()) continue;

        if (m_pendingBatch.size() > kMaxPendingBatch) {
            m_pendingBatch.erase(m_pendingBatch.begin(),
                                 m_pendingBatch.begin() + kDropCountOnOverflow);
        }
        m_pendingBatch.push_back(parseThreadtimeLine(line));
    }
}

void LogcatStreamer::flushBatch() {
    if (m_pendingBatch.isEmpty()) return;
    QVector<LogEntry> batch;
    batch.swap(m_pendingBatch);
    emit entriesBatchReady(batch);
}

} // namespace dl
