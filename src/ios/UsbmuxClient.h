#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <cstdint>

namespace dl {

struct UsbmuxDevice {
    int deviceId = 0;
    QString udid;
    QString connectionType;
    int productId = 0;
};

class UsbmuxClient {
public:
    static constexpr const char* kSocketPath = "/var/run/usbmuxd";
    static constexpr uint32_t kProtocolVersionPlist = 1;
    static constexpr uint32_t kMessagePlist = 8;
    static constexpr uint32_t kMaxResponseBytes = 4 * 1024 * 1024;

    static QString normalizeUdid(const QString& udid);

    static QByteArray buildPacket(uint32_t tag, const QByteArray& plistXml);
    static bool parsePacketHeader(const QByteArray& raw16,
                                  uint32_t& length,
                                  uint32_t& version,
                                  uint32_t& message,
                                  uint32_t& tag);
    static QVector<UsbmuxDevice> parseListDevicesPlist(const QByteArray& plistData,
                                                       bool usbOnly = true);

    static QVector<UsbmuxDevice> listUsbDevices(QString* errorOut = nullptr);
    static int findDeviceIdByUdid(const QString& udid, QString* errorOut = nullptr);
    static int connectToDevicePort(int deviceId, uint16_t port, int timeoutMs = 600,
                                   QString* errorOut = nullptr);
};

} // namespace dl
