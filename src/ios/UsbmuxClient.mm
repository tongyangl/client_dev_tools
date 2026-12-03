#include "ios/UsbmuxClient.h"

#import <Foundation/Foundation.h>

#include <QtEndian>

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace dl {

namespace {

int connectUnixUsbmux(int timeoutMs, QString* errorOut) {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        if (errorOut) *errorOut = QStringLiteral("无法创建 Unix socket");
        return -1;
    }
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, UsbmuxClient::kSocketPath, sizeof(addr.sun_path) - 1);

    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        if (errorOut) *errorOut = QStringLiteral("无法连接 /var/run/usbmuxd: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        ::close(fd);
        return -1;
    }
    (void)timeoutMs;
    return fd;
}

bool sendAllWithTimeout(int fd, const QByteArray& data, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    qsizetype sent = 0;
    while (sent < data.size()) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const int rem = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd { fd, POLLOUT, 0 };
        if (::poll(&pfd, 1, std::max(1, rem)) <= 0) return false;
        const ssize_t n = ::send(fd, data.constData() + sent,
                                 static_cast<size_t>(data.size() - sent), 0);
        if (n > 0) sent += static_cast<qsizetype>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

bool recvExactWithTimeout(int fd, char* dst, size_t len, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    size_t got = 0;
    while (got < len) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const int rem = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd { fd, POLLIN, 0 };
        if (::poll(&pfd, 1, std::max(1, rem)) <= 0) return false;
        const ssize_t n = ::recv(fd, dst + got, len - got, 0);
        if (n > 0) got += static_cast<size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

bool readUsbmuxPlistResponse(int fd, int timeoutMs, QByteArray& outPlist, QString* errorOut) {
    QByteArray hdr(16, Qt::Uninitialized);
    if (!recvExactWithTimeout(fd, hdr.data(), 16, timeoutMs)) {
        if (errorOut) *errorOut = QStringLiteral("读取 usbmuxd 响应头超时");
        return false;
    }
    uint32_t length = 0, version = 0, message = 0, tag = 0;
    if (!UsbmuxClient::parsePacketHeader(hdr, length, version, message, tag) ||
        length < 16 || length > UsbmuxClient::kMaxResponseBytes) {
        if (errorOut) *errorOut = QStringLiteral("usbmuxd 响应包头异常");
        return false;
    }
    const size_t bodyLen = length - 16;
    outPlist.resize(static_cast<qsizetype>(bodyLen));
    if (bodyLen > 0 && !recvExactWithTimeout(fd, outPlist.data(), bodyLen, timeoutMs)) {
        if (errorOut) *errorOut = QStringLiteral("读取 usbmuxd 响应载荷超时");
        return false;
    }
    return true;
}

QByteArray serializePlistDict(NSDictionary* dict) {
    @autoreleasepool {
        NSError* err = nil;
        NSData* data = [NSPropertyListSerialization dataWithPropertyList:dict
                                                                  format:NSPropertyListXMLFormat_v1_0
                                                                 options:0
                                                                   error:&err];
        if (!data) return {};
        return QByteArray(reinterpret_cast<const char*>(data.bytes), static_cast<qsizetype>(data.length));
    }
}

} // namespace

QString UsbmuxClient::normalizeUdid(const QString& udid) {
    QString out;
    out.reserve(udid.size());
    for (QChar ch : udid) {
        if (ch.isLetterOrNumber()) {
            out.append(ch.toUpper());
        }
    }
    return out;
}

QByteArray UsbmuxClient::buildPacket(uint32_t tag, const QByteArray& plistXml) {
    const uint32_t totalLen = static_cast<uint32_t>(16 + plistXml.size());
    uint32_t hdr[4] = {
        qToLittleEndian(totalLen),
        qToLittleEndian(kProtocolVersionPlist),
        qToLittleEndian(kMessagePlist),
        qToLittleEndian(tag),
    };
    QByteArray out;
    out.reserve(static_cast<qsizetype>(totalLen));
    out.append(reinterpret_cast<const char*>(hdr), 16);
    out.append(plistXml);
    return out;
}

bool UsbmuxClient::parsePacketHeader(const QByteArray& raw16,
                                     uint32_t& length,
                                     uint32_t& version,
                                     uint32_t& message,
                                     uint32_t& tag) {
    if (raw16.size() < 16) return false;
    uint32_t hdr[4]{};
    std::memcpy(hdr, raw16.constData(), 16);
    length = qFromLittleEndian(hdr[0]);
    version = qFromLittleEndian(hdr[1]);
    message = qFromLittleEndian(hdr[2]);
    tag = qFromLittleEndian(hdr[3]);
    return true;
}

QVector<UsbmuxDevice> UsbmuxClient::parseListDevicesPlist(const QByteArray& plistData, bool usbOnly) {
    QVector<UsbmuxDevice> result;
    if (plistData.isEmpty()) return result;

    @autoreleasepool {
        NSData* nsData = [NSData dataWithBytes:plistData.constData() length:static_cast<NSUInteger>(plistData.size())];
        NSError* err = nil;
        id root = [NSPropertyListSerialization propertyListWithData:nsData
                                                            options:NSPropertyListImmutable
                                                             format:nil
                                                              error:&err];
        if (![root isKindOfClass:[NSDictionary class]]) return result;
        NSArray* list = [(NSDictionary*)root objectForKey:@"DeviceList"];
        if (![list isKindOfClass:[NSArray class]]) return result;

        for (id entry in list) {
            if (![entry isKindOfClass:[NSDictionary class]]) continue;
            NSDictionary* dict = (NSDictionary*)entry;
            NSDictionary* props = [dict objectForKey:@"Properties"];
            if (![props isKindOfClass:[NSDictionary class]]) continue;

            NSString* connType = [props objectForKey:@"ConnectionType"];
            QString connStr = [connType isKindOfClass:[NSString class]]
                                  ? QString::fromNSString(connType)
                                  : QString();
            if (usbOnly && connStr.compare(QStringLiteral("USB"), Qt::CaseInsensitive) != 0) {
                continue;
            }

            NSString* serial = [props objectForKey:@"SerialNumber"];
            NSNumber* devId = [props objectForKey:@"DeviceID"];
            if (!devId) devId = [dict objectForKey:@"DeviceID"];
            NSNumber* prodId = [props objectForKey:@"ProductID"];

            UsbmuxDevice dev;
            dev.deviceId = [devId isKindOfClass:[NSNumber class]] ? devId.intValue : 0;
            dev.udid = [serial isKindOfClass:[NSString class]] ? QString::fromNSString(serial) : QString();
            dev.connectionType = connStr;
            dev.productId = [prodId isKindOfClass:[NSNumber class]] ? prodId.intValue : 0;
            if (dev.deviceId > 0 && !dev.udid.isEmpty()) {
                result.push_back(std::move(dev));
            }
        }
    }
    return result;
}

QVector<UsbmuxDevice> UsbmuxClient::listUsbDevices(QString* errorOut) {
    const int fd = connectUnixUsbmux(600, errorOut);
    if (fd < 0) return {};

    QByteArray plistXml;
    @autoreleasepool {
        NSDictionary* req = @{
            @"MessageType": @"ListDevices",
            @"ClientVersionString": @"DroidLens",
            @"ProgName": @"DroidLens",
        };
        plistXml = serializePlistDict(req);
    }

    const QByteArray packet = buildPacket(1, plistXml);
    QByteArray respPlist;
    const bool ok = sendAllWithTimeout(fd, packet, 600) &&
                    readUsbmuxPlistResponse(fd, 800, respPlist, errorOut);
    ::close(fd);
    if (!ok) return {};

    return parseListDevicesPlist(respPlist, true);
}

int UsbmuxClient::findDeviceIdByUdid(const QString& udid, QString* errorOut) {
    const QString target = normalizeUdid(udid);
    if (target.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("UDID 为空");
        return -1;
    }
    const auto devs = listUsbDevices(errorOut);
    for (const auto& d : devs) {
        if (normalizeUdid(d.udid) == target) {
            return d.deviceId;
        }
    }
    if (errorOut && errorOut->isEmpty()) {
        *errorOut = QStringLiteral("未通过 usbmuxd 找到 USB 连接的 iOS 设备: ") + udid;
    }
    return -1;
}

int UsbmuxClient::connectToDevicePort(int deviceId, uint16_t port, int timeoutMs, QString* errorOut) {
    const int fd = connectUnixUsbmux(timeoutMs, errorOut);
    if (fd < 0) return -1;

    // CRITICAL: PortNumber must be converted to network byte order via htons(port)
    const uint16_t netPort = htons(port);
    QByteArray plistXml;
    @autoreleasepool {
        NSDictionary* req = @{
            @"MessageType": @"Connect",
            @"ClientVersionString": @"DroidLens",
            @"ProgName": @"DroidLens",
            @"DeviceID": @(deviceId),
            @"PortNumber": @(netPort),
        };
        plistXml = serializePlistDict(req);
    }

    QByteArray respPlist;
    if (!sendAllWithTimeout(fd, buildPacket(2, plistXml), timeoutMs) ||
        !readUsbmuxPlistResponse(fd, timeoutMs, respPlist, errorOut)) {
        ::close(fd);
        return -1;
    }

    int resultNumber = -1;
    @autoreleasepool {
        NSData* nsData = [NSData dataWithBytes:respPlist.constData() length:static_cast<NSUInteger>(respPlist.size())];
        id root = [NSPropertyListSerialization propertyListWithData:nsData
                                                            options:NSPropertyListImmutable
                                                             format:nil
                                                              error:nil];
        if ([root isKindOfClass:[NSDictionary class]]) {
            NSNumber* num = [(NSDictionary*)root objectForKey:@"Number"];
            if ([num isKindOfClass:[NSNumber class]]) {
                resultNumber = num.intValue;
            }
        }
    }

    if (resultNumber != 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("usbmuxd Connect 端口 %1 被拒绝 (Number=%2)").arg(port).arg(resultNumber);
        }
        ::close(fd);
        return -1;
    }

    return fd;
}

} // namespace dl
