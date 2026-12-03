#include "ios/IosSyslogStreamer.h"

#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

namespace dl {

IosSyslogStreamer::IosSyslogStreamer(QObject* parent)
    : QObject(parent),
      m_batchTimer(new QTimer(this)) {
    m_batchTimer->setInterval(kBatchIntervalMs);
    connect(m_batchTimer, &QTimer::timeout, this, &IosSyslogStreamer::flushBatch);
}

IosSyslogStreamer::~IosSyslogStreamer() {
    stop();
}

void IosSyslogStreamer::setTools(const QString& simctlPath, const QString& syslogToolPath) {
    m_simctlPath = simctlPath;
    m_syslogToolPath = syslogToolPath;
}

LogEntry IosSyslogStreamer::parseSyslogLine(const QString& line) {
    LogEntry entry;
    entry.rawLine = line;
    entry.level = QLatin1Char('I');

    // Format 1: Apple unified log stream (--style syslog)
    // 2026-12-04 03:10:12.123456+0800  localhost MyApp[1234]: (UIKitCore) [com.apple.uikit:view] <Error> message
    static const QRegularExpression appleRe(QStringLiteral(
        R"(^(?:\d{4}-)?(\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2}\.\d{3})\d*(?:[+-]\d{4})?\s+\S+\s+([^\[\s]+)\[(\d+)\](?::|\[\w+\]:)\s*(.*)$)"));
    auto m = appleRe.match(line);
    if (m.hasMatch()) {
        entry.timestamp = m.captured(1);
        entry.tag = m.captured(2);
        entry.pid = m.captured(3);
        entry.message = m.captured(4);
        const QString lower = entry.message.toLower();
        if (lower.contains(QStringLiteral("<fault>")) || lower.contains(QStringLiteral("fault:"))) entry.level = QLatin1Char('F');
        else if (lower.contains(QStringLiteral("<error>")) || lower.contains(QStringLiteral("error:"))) entry.level = QLatin1Char('E');
        else if (lower.contains(QStringLiteral("<warning>")) || lower.contains(QStringLiteral("warn"))) entry.level = QLatin1Char('W');
        else if (lower.contains(QStringLiteral("<debug>"))) entry.level = QLatin1Char('D');
        return entry;
    }

    // Format 2: idevicesyslog / pymobiledevice3 syslog
    // Dec  4 03:10:12 iPhone MyApp(UIKit)[567] <Notice>: Hello world
    static const QRegularExpression ideviceRe(QStringLiteral(
        R"(^([A-Z][a-z]{2}\s+\d+\s+\d{2}:\d{2}:\d{2})\s+\S+\s+([^\[\s]+)\[(\d+)\]\s*<([A-Za-z]+)>:\s*(.*)$)"));
    m = ideviceRe.match(line);
    if (m.hasMatch()) {
        entry.timestamp = m.captured(1);
        entry.tag = m.captured(2);
        entry.pid = m.captured(3);
        const QString lvl = m.captured(4).toLower();
        if (lvl == QStringLiteral("fault") || lvl == QStringLiteral("critical") || lvl == QStringLiteral("alert")) entry.level = QLatin1Char('F');
        else if (lvl == QStringLiteral("error")) entry.level = QLatin1Char('E');
        else if (lvl == QStringLiteral("warning") || lvl == QStringLiteral("warn")) entry.level = QLatin1Char('W');
        else if (lvl == QStringLiteral("debug")) entry.level = QLatin1Char('D');
        else entry.level = QLatin1Char('I');
        entry.message = m.captured(5);
        return entry;
    }

    entry.message = line;
    return entry;
}

void IosSyslogStreamer::start(const QString& udid, bool isSimulator) {
    stop();
    if (udid.isEmpty()) {
        emit streamError(QStringLiteral("无法启动 iOS Syslog：UDID 为空"));
        return;
    }

    QString program;
    QStringList args;
    if (isSimulator) {
        if (m_simctlPath.isEmpty()) {
            emit streamError(QStringLiteral("未找到 simctl，无法采集模拟器日志"));
            return;
        }
        program = m_simctlPath;
        args << QStringLiteral("spawn") << udid << QStringLiteral("log") << QStringLiteral("stream")
             << QStringLiteral("--style") << QStringLiteral("syslog")
             << QStringLiteral("--level") << QStringLiteral("debug");
    } else {
        if (m_syslogToolPath.isEmpty()) {
            emit streamError(QStringLiteral("未找到 idevicesyslog 或 pymobiledevice3，无法采集 iOS 真机日志"));
            return;
        }
        program = m_syslogToolPath;
        const QString base = QFileInfo(program).fileName().toLower();
        if (base.contains(QStringLiteral("pymobiledevice3"))) {
            args << QStringLiteral("syslog") << QStringLiteral("live")
                 << QStringLiteral("--udid") << udid;
        } else {
            args << QStringLiteral("-u") << udid;
        }
    }

    m_lineBuffer.clear();
    m_pendingBatch.clear();

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &IosSyslogStreamer::onReadyRead);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            emit streamError(QStringLiteral("无法启动 iOS Syslog 进程"));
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

    m_process->start(program, args);
    if (!m_process->waitForStarted(3000)) {
        emit streamError(QStringLiteral("启动 iOS Syslog 超时"));
        stop();
        return;
    }
    m_batchTimer->start();
}

void IosSyslogStreamer::stop() {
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

void IosSyslogStreamer::onReadyRead() {
    if (!m_process) return;
    m_lineBuffer.append(m_process->readAllStandardOutput());

    qsizetype nl = -1;
    while ((nl = m_lineBuffer.indexOf('\n')) >= 0) {
        QByteArray raw = m_lineBuffer.left(nl);
        m_lineBuffer.remove(0, nl + 1);
        if (raw.endsWith('\r')) raw.chop(1);
        const QString line = QString::fromUtf8(raw);
        if (line.isEmpty()) continue;

        m_pendingBatch.push_back(parseSyslogLine(line));
        if (m_pendingBatch.size() >= kBatchFlushCount) {
            flushBatch();
        }
    }
}

void IosSyslogStreamer::flushBatch() {
    if (m_pendingBatch.isEmpty()) return;
    QVector<LogEntry> batch;
    batch.swap(m_pendingBatch);
    emit entriesBatchReady(batch);
}

} // namespace dl
