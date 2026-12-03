#include "adb/AdbClient.h"

#include <QTcpSocket>
#include <QTimer>

namespace dl {

AdbClient::AdbClient(QObject* parent)
    : QObject(parent),
      m_socket(new QTcpSocket(this)),
      m_reconnectTimer(new QTimer(this)) {
    m_reconnectTimer->setSingleShot(true);
    m_reconnectTimer->setInterval(1500);

    connect(m_socket, &QTcpSocket::connected, this, &AdbClient::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &AdbClient::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &AdbClient::onDisconnected);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &AdbClient::onSocketError);
    connect(m_reconnectTimer, &QTimer::timeout, this, &AdbClient::connectToAdb);
}

AdbClient::~AdbClient() {
    stopTracking();
}

QByteArray AdbClient::encodeAdbRequest(const QString& command) {
    const QByteArray payload = command.toUtf8();
    const QByteArray prefix = QString::asprintf("%04x", static_cast<unsigned int>(payload.size())).toLatin1();
    return prefix + payload;
}

QVector<QPair<QString, QString>> AdbClient::parseTrackDevicesPayload(const QString& payload) {
    QVector<QPair<QString, QString>> result;
    const QStringList lines = payload.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) continue;
        QStringList parts = line.split(QLatin1Char('\t'), Qt::SkipEmptyParts);
        if (parts.size() < 2) {
            parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        }
        if (parts.size() >= 2) {
            result.push_back({parts.at(0).trimmed(), parts.at(1).trimmed()});
        }
    }
    return result;
}

void AdbClient::startTracking() {
    if (m_running) return;
    m_running = true;
    connectToAdb();
}

void AdbClient::stopTracking() {
    m_running = false;
    m_reconnectTimer->stop();
    m_handshakeDone = false;
    m_readBuffer.clear();
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
}

bool AdbClient::isConnected() const {
    return m_socket->state() == QAbstractSocket::ConnectedState && m_handshakeDone;
}

void AdbClient::connectToAdb() {
    if (!m_running) return;
    m_handshakeDone = false;
    m_readBuffer.clear();
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
    m_socket->connectToHost(QStringLiteral("127.0.0.1"), 5037);
}

void AdbClient::onConnected() {
    m_handshakeDone = false;
    m_readBuffer.clear();
    const QByteArray req = encodeAdbRequest(QStringLiteral("host:track-devices"));
    m_socket->write(req);
    m_socket->flush();
}

void AdbClient::onReadyRead() {
    m_readBuffer.append(m_socket->readAll());
    processBuffer();
}

void AdbClient::processBuffer() {
    if (!m_handshakeDone) {
        if (m_readBuffer.size() < 4) return;
        const QByteArray status = m_readBuffer.left(4);
        m_readBuffer.remove(0, 4);
        if (status != "OKAY") {
            emit connectionError(QStringLiteral("ADB host:track-devices 握手失败: %1")
                                     .arg(QString::fromUtf8(status)));
            m_socket->abort();
            scheduleReconnect();
            return;
        }
        m_handshakeDone = true;
        emit connected();
    }

    while (m_readBuffer.size() >= 4) {
        bool ok = false;
        const int len = QString::fromLatin1(m_readBuffer.left(4)).toInt(&ok, 16);
        if (!ok || len < 0 || len > kMaxPayloadBytes) {
            emit connectionError(QStringLiteral("ADB track-devices 帧长度异常"));
            m_socket->abort();
            scheduleReconnect();
            return;
        }
        if (m_readBuffer.size() < 4 + len) {
            break;
        }
        const QByteArray body = m_readBuffer.mid(4, len);
        m_readBuffer.remove(0, 4 + len);
        emit rawDevicesUpdated(parseTrackDevicesPayload(QString::fromUtf8(body)));
    }
}

void AdbClient::onDisconnected() {
    const bool wasConnected = m_handshakeDone;
    m_handshakeDone = false;
    if (wasConnected) {
        emit disconnected();
    }
    scheduleReconnect();
}

void AdbClient::onSocketError() {
    emit connectionError(m_socket->errorString());
    scheduleReconnect();
}

void AdbClient::scheduleReconnect() {
    if (!m_running) return;
    if (!m_reconnectTimer->isActive()) {
        m_reconnectTimer->start();
    }
}

} // namespace dl
