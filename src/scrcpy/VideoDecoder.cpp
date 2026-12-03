#include "scrcpy/VideoDecoder.h"

#include <QSize>

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
}

namespace dl {

namespace {

enum AVPixelFormat selectVideoToolboxFormat(AVCodecContext*, const enum AVPixelFormat* pixFmts) {
    for (const enum AVPixelFormat* p = pixFmts; *p != AV_PIX_FMT_NONE; ++p) {
        if (*p == AV_PIX_FMT_VIDEOTOOLBOX) {
            return AV_PIX_FMT_VIDEOTOOLBOX;
        }
    }
    return pixFmts[0];
}

} // namespace

VideoDecoder::VideoDecoder() {
    const vImage_YpCbCrPixelRange videoRange = {16, 128, 235, 240, 255, 0, 255, 1};
    const vImage_YpCbCrPixelRange fullRange = {0, 128, 255, 255, 255, 1, 255, 0};

    const vImage_Error err1 = vImageConvert_YpCbCrToARGB_GenerateConversion(
        kvImage_YpCbCrToARGBMatrix_ITU_R_709_2,
        &videoRange,
        &m_videoRangeInfo,
        kvImage420Yp8_CbCr8,
        kvImageARGB8888,
        kvImageNoFlags);

    const vImage_Error err2 = vImageConvert_YpCbCrToARGB_GenerateConversion(
        kvImage_YpCbCrToARGBMatrix_ITU_R_709_2,
        &fullRange,
        &m_fullRangeInfo,
        kvImage420Yp8_CbCr8,
        kvImageARGB8888,
        kvImageNoFlags);

    m_vImageReady = (err1 == kvImageNoError && err2 == kvImageNoError);
}

VideoDecoder::~VideoDecoder() {
    close();
}

bool VideoDecoder::open(bool preferHardware, QString* errorOut) {
    close();

    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) {
        if (errorOut) *errorOut = QStringLiteral("FFmpeg 缺少 H.264 解码器");
        return false;
    }

    m_codecCtx = avcodec_alloc_context3(codec);
    if (!m_codecCtx) {
        if (errorOut) *errorOut = QStringLiteral("无法分配 AVCodecContext");
        return false;
    }

    m_codecCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;
    m_codecCtx->flags2 |= AV_CODEC_FLAG2_FAST;
    m_codecCtx->thread_count = preferHardware ? 1 : 4;

    if (preferHardware) {
        if (av_hwdevice_ctx_create(&m_hwDeviceCtx, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, nullptr, nullptr, 0) == 0) {
            m_codecCtx->hw_device_ctx = av_buffer_ref(m_hwDeviceCtx);
            m_codecCtx->get_format = selectVideoToolboxFormat;
            m_hwAccel = true;
        }
    }

    if (avcodec_open2(m_codecCtx, codec, nullptr) < 0) {
        if (preferHardware) {
            // Recursive fallback to software decoding
            return open(false, errorOut);
        }
        close();
        if (errorOut) *errorOut = QStringLiteral("无法打开 H.264 解码器");
        return false;
    }

    m_frame = av_frame_alloc();
    m_swFrame = av_frame_alloc();
    m_packet = av_packet_alloc();
    if (!m_frame || !m_swFrame || !m_packet) {
        close();
        if (errorOut) *errorOut = QStringLiteral("无法分配 FFmpeg 帧缓冲");
        return false;
    }
    return true;
}

void VideoDecoder::close() {
    m_pendingConfig.clear();
    m_hwAccel = false;
    if (m_packet) {
        av_packet_free(&m_packet);
    }
    if (m_swFrame) {
        av_frame_free(&m_swFrame);
    }
    if (m_frame) {
        av_frame_free(&m_frame);
    }
    if (m_codecCtx) {
        avcodec_free_context(&m_codecCtx);
    }
    if (m_hwDeviceCtx) {
        av_buffer_unref(&m_hwDeviceCtx);
    }
}

bool VideoDecoder::decodePacket(const uint8_t* data,
                                int size,
                                bool isConfig,
                                LatestFrameBuffer& outBuffer,
                                QSize* decodedSizeOut) {
    if (!m_codecCtx || !data || size <= 0) {
        return false;
    }

    if (isConfig) {
        m_pendingConfig.append(reinterpret_cast<const char*>(data), size);
        return false;
    }

    QByteArray combined;
    const uint8_t* sendData = data;
    int sendSize = size;
    if (!m_pendingConfig.isEmpty()) {
        combined.reserve(m_pendingConfig.size() + size);
        combined.append(m_pendingConfig);
        combined.append(reinterpret_cast<const char*>(data), size);
        m_pendingConfig.clear();
        sendData = reinterpret_cast<const uint8_t*>(combined.constData());
        sendSize = static_cast<int>(combined.size());
    }

    av_packet_unref(m_packet);
    if (av_new_packet(m_packet, sendSize) < 0) {
        return false;
    }
    std::memcpy(m_packet->data, sendData, static_cast<size_t>(sendSize));

    int ret = avcodec_send_packet(m_codecCtx, m_packet);
    av_packet_unref(m_packet);
    if (ret < 0) {
        return false;
    }

    bool produced = false;
    while ((ret = avcodec_receive_frame(m_codecCtx, m_frame)) == 0) {
        const AVFrame* src = m_frame;
        if (m_frame->format == AV_PIX_FMT_VIDEOTOOLBOX) {
            av_frame_unref(m_swFrame);
            m_swFrame->format = AV_PIX_FMT_NV12;
            if (av_hwframe_transfer_data(m_swFrame, m_frame, 0) < 0) {
                av_frame_unref(m_frame);
                continue;
            }
            m_swFrame->color_range = m_frame->color_range;
            m_swFrame->colorspace = m_frame->colorspace;
            src = m_swFrame;
        }

        if (convertFrameToRgb32(src, outBuffer)) {
            if (decodedSizeOut) {
                *decodedSizeOut = QSize(src->width, src->height);
            }
            produced = true;
        }
        av_frame_unref(m_frame);
    }
    return produced;
}

bool VideoDecoder::convertFrameToRgb32(const AVFrame* frame, LatestFrameBuffer& outBuffer) {
    if (!frame || frame->width <= 0 || frame->height <= 0 || !m_vImageReady) {
        return false;
    }

    QImage& dstImg = outBuffer.acquireWriteBuffer(frame->width, frame->height);
    vImage_Buffer dstBuf{
        dstImg.bits(),
        static_cast<vImagePixelCount>(frame->height),
        static_cast<vImagePixelCount>(frame->width),
        static_cast<size_t>(dstImg.bytesPerLine()),
    };

    const bool fullRange = (frame->color_range == AVCOL_RANGE_JPEG ||
                            frame->format == AV_PIX_FMT_YUVJ420P);
    const vImage_YpCbCrToARGB& convInfo = fullRange ? m_fullRangeInfo : m_videoRangeInfo;
    // QImage::Format_RGB32 in little-endian memory layout is BGRA (B, G, R, A)
    static constexpr uint8_t kBgraPermute[4] = {3, 2, 1, 0};

    vImage_Error err = kvImageInvalidParameter;
    if (frame->format == AV_PIX_FMT_NV12) {
        vImage_Buffer srcYp{
            frame->data[0],
            static_cast<vImagePixelCount>(frame->height),
            static_cast<vImagePixelCount>(frame->width),
            static_cast<size_t>(frame->linesize[0]),
        };
        vImage_Buffer srcCbCr{
            frame->data[1],
            static_cast<vImagePixelCount>((frame->height + 1) / 2),
            static_cast<vImagePixelCount>((frame->width + 1) / 2),
            static_cast<size_t>(frame->linesize[1]),
        };
        err = vImageConvert_420Yp8_CbCr8ToARGB8888(
            &srcYp, &srcCbCr, &dstBuf, &convInfo, kBgraPermute, 255, kvImageNoFlags);
    } else if (frame->format == AV_PIX_FMT_YUV420P || frame->format == AV_PIX_FMT_YUVJ420P) {
        vImage_Buffer srcYp{
            frame->data[0],
            static_cast<vImagePixelCount>(frame->height),
            static_cast<vImagePixelCount>(frame->width),
            static_cast<size_t>(frame->linesize[0]),
        };
        vImage_Buffer srcCb{
            frame->data[1],
            static_cast<vImagePixelCount>((frame->height + 1) / 2),
            static_cast<vImagePixelCount>((frame->width + 1) / 2),
            static_cast<size_t>(frame->linesize[1]),
        };
        vImage_Buffer srcCr{
            frame->data[2],
            static_cast<vImagePixelCount>((frame->height + 1) / 2),
            static_cast<vImagePixelCount>((frame->width + 1) / 2),
            static_cast<size_t>(frame->linesize[2]),
        };
        err = vImageConvert_420Yp8_Cb8_Cr8ToARGB8888(
            &srcYp, &srcCb, &srcCr, &dstBuf, &convInfo, kBgraPermute, 255, kvImageNoFlags);
    }

    if (err != kvImageNoError) {
        return false;
    }

    outBuffer.commitWriteBuffer();
    return true;
}

} // namespace dl
