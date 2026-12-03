#include "hdc/HilogStreamer.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

namespace dl {

HilogStreamer::HilogStreamer(QObject* parent)
    : QObject(parent),
      m_batchTimer(new QTimer(this)) {
    m_batchTimer->setInterval(kBatchIntervalMs);
    connect(m_batchTimer, &QTimer::timeout, this, &HilogStreamer::flushBatch);
}

HilogStreamer::~HilogStreamer() {
    stop();
}

LogEntry HilogStreamer::parseHilogLine(const QString& line) {
    LogEntry entry;
    entry.rawLine = line;
    entry.level = QLatin1Char('I');

    static const QRegularExpression re(QStringLiteral(
        R"(^(?:\d{4}-)?(\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3})\s+(\d+)\s+(\d+)\s+([VDIWEFA])\s+([^:]+?)\s*:\s?(.*)$)"));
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

void HilogStreamer::start(const QString& target) {
    stop();
    if (m_hdcPath.isEmpty() || target.isEmpty()) {
        emit streamError(QStringLiteral("无法启动 HiLog：缺少 hdc 路径或目标设备"));
        return;
    }

    m_lineBuffer.clear();
    m_pendingBatch.clear();

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &HilogStreamer::onReadyRead);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            emit streamError(QStringLiteral("无法启动 hdc hilog 进程"));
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

    m_process->start(m_hdcPath, {QStringLiteral("-t"), target, QStringLiteral("shell"), QStringLiteral("hilog")});
    if (!m_process->waitForStarted(3000)) {
        emit streamError(QStringLiteral("启动 hdc hilog 超时"));
        stop();
        return;
    }
    m_batchTimer->start();
}

void HilogStreamer::stop() {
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

void HilogStreamer::onReadyRead() {
    if (!m_process) return;
    m_lineBuffer.append(m_process->readAllStandardOutput());

    qsizetype nl = -1;
    while ((nl = m_lineBuffer.indexOf('\n')) >= 0) {
        QByteArray raw = m_lineBuffer.left(nl);
        m_lineBuffer.remove(0, nl + 1);
        if (raw.endsWith('\r')) raw.chop(1);
        const QString line = QString::fromUtf8(raw);
        if (line.isEmpty()) continue;

        if (m_pendingBatch.size() > kMaxPendingBatch) {
            m_pendingBatch.erase(m_pendingBatch.begin(),
                                 m_pendingBatch.begin() + kDropCountOnOverflow);
        }
        m_pendingBatch.push_back(parseHilogLine(line));
    }
}

void HilogStreamer::flushBatch() {
    if (m_pendingBatch.isEmpty()) return;
    QVector<LogEntry> batch;
    batch.swap(m_pendingBatch);
    emit entriesBatchReady(batch);
}

} // namespace dl
