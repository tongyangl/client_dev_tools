#pragma once

#include "scrcpy/FrameBuffer.h"

#include <QByteArray>
#include <QString>

#include <Accelerate/Accelerate.h>
#include <cstdint>

struct AVCodecContext;
struct AVBufferRef;
struct AVFrame;
struct AVPacket;

namespace dl {

class VideoDecoder {
public:
    VideoDecoder();
    ~VideoDecoder();

    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    bool open(bool preferHardware = true, QString* errorOut = nullptr);
    void close();

    bool isHardwareAccelerated() const { return m_hwAccel; }
    bool decodePacket(const uint8_t* data,
                      int size,
                      bool isConfig,
                      LatestFrameBuffer& outBuffer,
                      QSize* decodedSizeOut = nullptr);

private:
    bool convertFrameToRgb32(const AVFrame* frame, LatestFrameBuffer& outBuffer);

    AVCodecContext* m_codecCtx = nullptr;
    AVBufferRef* m_hwDeviceCtx = nullptr;
    AVFrame* m_frame = nullptr;
    AVFrame* m_swFrame = nullptr;
    AVPacket* m_packet = nullptr;

    QByteArray m_pendingConfig;
    bool m_hwAccel = false;

    vImage_YpCbCrToARGB m_videoRangeInfo{};
    vImage_YpCbCrToARGB m_fullRangeInfo{};
    bool m_vImageReady = false;
};

} // namespace dl
