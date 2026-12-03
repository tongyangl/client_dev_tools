#pragma once

#include <QSize>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mach/message.h>

namespace dl {

#pragma pack(push, 4)
struct DLIndigoTouch {
    uint32_t field1;
    uint32_t field2;
    uint32_t field3;
    double xRatio;
    double yRatio;
    double field6;
    double field7;
    double field8;
    uint32_t field9;
    uint32_t field10;
    uint32_t field11;
    uint32_t field12;
    uint32_t field13;
    double field14;
    double field15;
    double field16;
    double field17;
    double field18;
};

struct DLIndigoPayload {
    uint32_t field1;
    uint64_t timestamp;
    uint32_t field3;
    uint32_t eventKind;
    uint32_t field5;
    uint32_t field6;
    uint32_t field7;
    DLIndigoTouch touch;
};

struct DLIndigoMessage {
    mach_msg_header_t header;
    uint32_t innerSize;
    uint8_t eventType;
    uint8_t pad1;
    uint8_t pad2;
    uint8_t pad3;
    DLIndigoPayload payload;
};
#pragma pack(pop)

static_assert(sizeof(mach_msg_header_t) == 0x18, "mach_msg_header_t must be 0x18 bytes");
static_assert(sizeof(DLIndigoTouch) == 0x70, "DLIndigoTouch must be 0x70 bytes");
static_assert(sizeof(DLIndigoPayload) == 0x90, "DLIndigoPayload must be 0x90 bytes");
static_assert(sizeof(DLIndigoMessage) == 0xB0, "DLIndigoMessage must be 0xB0 bytes");

class IosSimulatorBridge {
public:
    using FrameCallback = std::function<void(const uint8_t* bgraData, int width, int height, int bytesPerRow)>;

    IosSimulatorBridge();
    ~IosSimulatorBridge();

    IosSimulatorBridge(const IosSimulatorBridge&) = delete;
    IosSimulatorBridge& operator=(const IosSimulatorBridge&) = delete;

    static bool validateIndigoWireLayout();

    bool start(const QString& udid, FrameCallback onFrame, QString* errorOut = nullptr);
    void stop();

    bool isRunning() const;
    bool isHidReady() const;

    bool sendTouchRatio(double xRatio, double yRatio, bool down, uint32_t edge = 0);
    bool sendSwipeRatio(double x1, double y1, double x2, double y2, int steps = 12, uint32_t edge = 0);
    bool sendLeftEdgeBack();
    bool sendHardwareButton(uint32_t buttonCode); // 0=Home, 1=Lock
    bool sendKeyUsage(uint32_t hidUsageCode);

private:
    struct Impl;
    Impl* m_impl = nullptr;
};

} // namespace dl
