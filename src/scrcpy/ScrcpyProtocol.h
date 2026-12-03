#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include <cstdint>

namespace dl {

struct ScrcpyPacketHeader {
    bool isResolutionMeta = false;
    bool isConfig = false;
    bool isKeyFrame = false;
    uint64_t ptsUs = 0;
    uint32_t size = 0;
    uint32_t metaWidth = 0;
    uint32_t metaHeight = 0;
};

struct ScrcpyCodecMetaV3 {
    uint32_t codecId = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct ScrcpyDeviceMessage {
    enum class Type {
        Clipboard = 0,
        AckClipboard = 1,
        UhidOutput = 2,
    };

    Type type = Type::Clipboard;
    QString clipboardText;
    uint64_t ackSequence = 0;
};

enum class ScrcpyCopyKey : uint8_t {
    None = 0,
    Copy = 1,
    Cut = 2,
};

enum class AndroidMotionAction : uint8_t {
    Down = 0,
    Up = 1,
    Move = 2,
    Cancel = 3,
};

class ScrcpyProtocol {
public:
    static constexpr uint32_t kMaxClipboardTextBytes = 262130;
    static constexpr uint32_t kMaxDeviceClipboardBytes = 4 * 1024 * 1024;
    static constexpr uint32_t kMaxVideoPacketBytes = 32 * 1024 * 1024;

    static QString buildServerLaunchCommand(const QString& version,
                                            const QString& scidHex,
                                            int maxSize,
                                            int bitRate,
                                            int maxFps,
                                            bool control = true,
                                            bool cleanup = true);

    static ScrcpyPacketHeader parseVideoPacketHeader(const uint8_t data[12], int majorVersion);
    static ScrcpyCodecMetaV3 parseCodecMetaV3(const uint8_t data[12]);

    static QByteArray encodeKeyEvent(uint8_t action, int32_t keyCode, int32_t repeat = 0, int32_t metaState = 0);
    static QByteArray encodeInjectText(const QString& text);
    static QByteArray encodeTouchEvent(uint8_t action,
                                       uint64_t pointerId,
                                       int32_t x,
                                       int32_t y,
                                       uint16_t screenWidth,
                                       uint16_t screenHeight,
                                       uint16_t pressure = 0xFFFF,
                                       uint32_t actionButton = 1,
                                       uint32_t buttons = 1);
    static QByteArray encodeScrollEvent(int32_t x,
                                        int32_t y,
                                        uint16_t screenWidth,
                                        uint16_t screenHeight,
                                        double hScroll,
                                        double vScroll,
                                        uint32_t buttons = 0);
    static QByteArray encodeBackOrScreenOn(uint8_t action);
    static QByteArray encodeGetClipboard(ScrcpyCopyKey copyKey = ScrcpyCopyKey::None);
    static QByteArray encodeSetClipboard(uint64_t sequence, const QString& text, bool paste);

    static int16_t floatToFixed16(double value);
    static QByteArray truncateUtf8(const QByteArray& utf8, uint32_t maxBytes);

    static bool parseDeviceMessages(QByteArray& buffer,
                                    QVector<ScrcpyDeviceMessage>& outMessages,
                                    QString* errorOut = nullptr);
};

} // namespace dl
