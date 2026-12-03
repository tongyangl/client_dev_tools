#pragma once

#include <QByteArray>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

class QTcpSocket;
class QTimer;

namespace dl {

class AdbClient : public QObject {
    Q_OBJECT
public:
    explicit AdbClient(QObject* parent = nullptr);
    ~AdbClient() override;

    void startTracking();
    void stopTracking();
    bool isConnected() const;

    static QByteArray encodeAdbRequest(const QString& command);
    static QVector<QPair<QString, QString>> parseTrackDevicesPayload(const QString& payload);

signals:
    void rawDevicesUpdated(const QVector<QPair<QString, QString>>& devices);
    void connected();
    void disconnected();
    void connectionError(const QString& error);

private slots:
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onSocketError();
    void scheduleReconnect();

private:
    static constexpr int kMaxPayloadBytes = 1024 * 1024;

    void connectToAdb();
    void processBuffer();

    QTcpSocket* m_socket = nullptr;
    QTimer* m_reconnectTimer = nullptr;
    QByteArray m_readBuffer;
    bool m_running = false;
    bool m_handshakeDone = false;
};

} // namespace dl
