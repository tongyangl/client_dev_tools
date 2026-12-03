#include "scrcpy/ScrcpyProtocol.h"

#include "core/EnvironmentChecker.h"

#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dl {

namespace {

void appendU8(QByteArray& buf, uint8_t v) {
    buf.append(static_cast<char>(v));
}

void appendU16BE(QByteArray& buf, uint16_t v) {
    uint16_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char*>(&be), sizeof(be));
}

void appendI16BE(QByteArray& buf, int16_t v) {
    appendU16BE(buf, static_cast<uint16_t>(v));
}

void appendU32BE(QByteArray& buf, uint32_t v) {
    uint32_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char*>(&be), sizeof(be));
}

void appendI32BE(QByteArray& buf, int32_t v) {
    appendU32BE(buf, static_cast<uint32_t>(v));
}

void appendU64BE(QByteArray& buf, uint64_t v) {
    uint64_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char*>(&be), sizeof(be));
}

uint16_t readU16BE(const uint8_t* p) {
    uint16_t be = 0;
    std::memcpy(&be, p, sizeof(be));
    return qFromBigEndian(be);
}

uint32_t readU32BE(const uint8_t* p) {
    uint32_t be = 0;
    std::memcpy(&be, p, sizeof(be));
    return qFromBigEndian(be);
}

uint64_t readU64BE(const uint8_t* p) {
    uint64_t be = 0;
    std::memcpy(&be, p, sizeof(be));
    return qFromBigEndian(be);
}

} // namespace

QString ScrcpyProtocol::buildServerLaunchCommand(const QString& version,
                                                 const QString& scidHex,
                                                 int maxSize,
                                                 int bitRate,
                                                 int maxFps,
                                                 bool control,
                                                 bool cleanup) {
    const QString ver = version.trimmed().isEmpty() ? QStringLiteral("4.0") : version.trimmed();
    const int major = EnvironmentChecker::parseScrcpyMajorVersion(ver);

    QStringList parts;
    parts << QStringLiteral("CLASSPATH=/data/local/tmp/scrcpy-server.jar")
          << QStringLiteral("app_process")
          << QStringLiteral("/")
          << QStringLiteral("com.genymobile.scrcpy.Server")
          << ver
          << QStringLiteral("scid=%1").arg(scidHex)
          << QStringLiteral("log_level=info")
          << QStringLiteral("video=true")
          << QStringLiteral("audio=false")
          << QStringLiteral("video_codec=h264")
          << QStringLiteral("tunnel_forward=true")
          << QStringLiteral("send_device_meta=true")
          << QStringLiteral("send_frame_meta=true")
          << QStringLiteral("send_dummy_byte=true")
          << QStringLiteral("control=%1").arg(control ? QStringLiteral("true") : QStringLiteral("false"))
          << QStringLiteral("cleanup=%1").arg(cleanup ? QStringLiteral("true") : QStringLiteral("false"));

    if (major < 4) {
        parts << QStringLiteral("send_codec_meta=true");
    }
    if (maxSize > 0) {
        parts << QStringLiteral("max_size=%1").arg(maxSize);
    }
    if (bitRate > 0) {
        parts << QStringLiteral("video_bit_rate=%1").arg(bitRate);
    }
    if (maxFps > 0) {
        parts << QStringLiteral("max_fps=%1").arg(maxFps);
    }
    return parts.join(QLatin1Char(' '));
}

ScrcpyPacketHeader ScrcpyProtocol::parseVideoPacketHeader(const uint8_t data[12], int majorVersion) {
    const uint64_t ptsAndFlags = readU64BE(data);
    const uint32_t word2 = readU32BE(data + 8);

    ScrcpyPacketHeader hdr;
    if (majorVersion >= 4) {
        const bool bit63 = ((ptsAndFlags >> 63) & 1ULL) != 0;
        if (bit63) {
            hdr.isResolutionMeta = true;
            hdr.metaWidth = static_cast<uint32_t>(ptsAndFlags & 0xFFFFFFFFULL);
            hdr.metaHeight = word2;
            hdr.size = 0;
            return hdr;
        }
        hdr.isConfig = ((ptsAndFlags >> 62) & 1ULL) != 0;
        hdr.isKeyFrame = ((ptsAndFlags >> 61) & 1ULL) != 0;
        hdr.ptsUs = ptsAndFlags & ((1ULL << 61) - 1ULL);
        hdr.size = word2;
    } else {
        hdr.isConfig = ((ptsAndFlags >> 63) & 1ULL) != 0;
        hdr.isKeyFrame = ((ptsAndFlags >> 62) & 1ULL) != 0;
        hdr.ptsUs = ptsAndFlags & ((1ULL << 62) - 1ULL);
        hdr.size = word2;
    }
    return hdr;
}

ScrcpyCodecMetaV3 ScrcpyProtocol::parseCodecMetaV3(const uint8_t data[12]) {
    ScrcpyCodecMetaV3 meta;
    meta.codecId = readU32BE(data);
    meta.width = readU32BE(data + 4);
    meta.height = readU32BE(data + 8);
    return meta;
}

int16_t ScrcpyProtocol::floatToFixed16(double value) {
    const double clamped = std::clamp(value, -1.0, 1.0);
    if (clamped >= 1.0) return 32767;
    if (clamped <= -1.0) return -32768;
    const long v = std::lround(clamped * 32768.0);
    return static_cast<int16_t>(std::clamp<long>(v, -32768, 32767));
}

QByteArray ScrcpyProtocol::truncateUtf8(const QByteArray& utf8, uint32_t maxBytes) {
    if (static_cast<uint32_t>(utf8.size()) <= maxBytes) {
        return utf8;
    }
    qsizetype len = static_cast<qsizetype>(maxBytes);
    // Avoid splitting multi-byte UTF-8 sequence by backing up over continuation bytes (10xxxxxx)
    while (len > 0 && (static_cast<uint8_t>(utf8.at(len)) & 0xC0) == 0x80) {
        --len;
    }
    return utf8.left(len);
}

QByteArray ScrcpyProtocol::encodeKeyEvent(uint8_t action, int32_t keyCode, int32_t repeat, int32_t metaState) {
    QByteArray buf;
    buf.reserve(14);
    appendU8(buf, 0);
    appendU8(buf, action);
    appendI32BE(buf, keyCode);
    appendI32BE(buf, repeat);
    appendI32BE(buf, metaState);
    return buf;
}

QByteArray ScrcpyProtocol::encodeInjectText(const QString& text) {
    const QByteArray utf8 = text.toUtf8();
    QByteArray buf;
    buf.reserve(5 + utf8.size());
    appendU8(buf, 1);
    appendU32BE(buf, static_cast<uint32_t>(utf8.size()));
    buf.append(utf8);
    return buf;
}

QByteArray ScrcpyProtocol::encodeTouchEvent(uint8_t action,
                                            uint64_t pointerId,
                                            int32_t x,
                                            int32_t y,
                                            uint16_t screenWidth,
                                            uint16_t screenHeight,
                                            uint16_t pressure,
                                            uint32_t actionButton,
                                            uint32_t buttons) {
    QByteArray buf;
    buf.reserve(32);
    appendU8(buf, 2);
    appendU8(buf, action);
    appendU64BE(buf, pointerId);
    appendI32BE(buf, x);
    appendI32BE(buf, y);
    appendU16BE(buf, screenWidth);
    appendU16BE(buf, screenHeight);
    appendU16BE(buf, pressure);
    appendU32BE(buf, actionButton);
    appendU32BE(buf, buttons);
    return buf;
}

QByteArray ScrcpyProtocol::encodeScrollEvent(int32_t x,
                                             int32_t y,
                                             uint16_t screenWidth,
                                             uint16_t screenHeight,
                                             double hScroll,
                                             double vScroll,
                                             uint32_t buttons) {
    QByteArray buf;
    buf.reserve(21);
    appendU8(buf, 3);
    appendI32BE(buf, x);
    appendI32BE(buf, y);
    appendU16BE(buf, screenWidth);
    appendU16BE(buf, screenHeight);
    appendI16BE(buf, floatToFixed16(hScroll));
    appendI16BE(buf, floatToFixed16(vScroll));
    appendU32BE(buf, buttons);
    return buf;
}

QByteArray ScrcpyProtocol::encodeBackOrScreenOn(uint8_t action) {
    QByteArray buf;
    buf.reserve(2);
    appendU8(buf, 4);
    appendU8(buf, action);
    return buf;
}

QByteArray ScrcpyProtocol::encodeGetClipboard(ScrcpyCopyKey copyKey) {
    QByteArray buf;
    buf.reserve(2);
    appendU8(buf, 8);
    appendU8(buf, static_cast<uint8_t>(copyKey));
    return buf;
}

QByteArray ScrcpyProtocol::encodeSetClipboard(uint64_t sequence, const QString& text, bool paste) {
    const QByteArray utf8 = truncateUtf8(text.toUtf8(), kMaxClipboardTextBytes);
    QByteArray buf;
    buf.reserve(14 + utf8.size());
    appendU8(buf, 9);
    appendU64BE(buf, sequence);
    appendU8(buf, paste ? 1 : 0);
    appendU32BE(buf, static_cast<uint32_t>(utf8.size()));
    buf.append(utf8);
    return buf;
}

bool ScrcpyProtocol::parseDeviceMessages(QByteArray& buffer,
                                         QVector<ScrcpyDeviceMessage>& outMessages,
                                         QString* errorOut) {
    while (!buffer.isEmpty()) {
        const auto* raw = reinterpret_cast<const uint8_t*>(buffer.constData());
        const uint8_t type = raw[0];

        if (type == 0) {
            // Clipboard: [0][4B len <= 4MiB][UTF-8]
            if (buffer.size() < 5) {
                return true;
            }
            const uint32_t len = readU32BE(raw + 1);
            if (len > kMaxDeviceClipboardBytes) {
                if (errorOut) *errorOut = QStringLiteral("设备剪贴板消息过大: %1").arg(len);
                return false;
            }
            if (buffer.size() < static_cast<qsizetype>(5 + len)) {
                return true;
            }
            ScrcpyDeviceMessage msg;
            msg.type = ScrcpyDeviceMessage::Type::Clipboard;
            msg.clipboardText = QString::fromUtf8(buffer.constData() + 5, static_cast<int>(len));
            outMessages.push_back(std::move(msg));
            buffer.remove(0, static_cast<qsizetype>(5 + len));
        } else if (type == 1) {
            // AckClipboard: [1][8B seq]
            if (buffer.size() < 9) {
                return true;
            }
            ScrcpyDeviceMessage msg;
            msg.type = ScrcpyDeviceMessage::Type::AckClipboard;
            msg.ackSequence = readU64BE(raw + 1);
            outMessages.push_back(std::move(msg));
            buffer.remove(0, 9);
        } else if (type == 2) {
            // UhidOutput: [2][2B id][2B size][size B] -> skip
            if (buffer.size() < 5) {
                return true;
            }
            const uint16_t size = readU16BE(raw + 3);
            if (buffer.size() < static_cast<qsizetype>(5 + size)) {
                return true;
            }
            buffer.remove(0, static_cast<qsizetype>(5 + size));
        } else {
            if (errorOut) *errorOut = QStringLiteral("未知 scrcpy 设备消息类型: %1").arg(type);
            return false;
        }
    }
    return true;
}

} // namespace dl
