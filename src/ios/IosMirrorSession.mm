#include "ios/IosMirrorSession.h"

#include "ios/IosSimulatorBridge.h"

#import <AVFoundation/AVFoundation.h>
#import <Accelerate/Accelerate.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreMediaIO/CMIOHardware.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QProcess>
#include <QRandomGenerator>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <time.h>

@interface DLIosCaptureDelegate : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@property (nonatomic, assign) dl::IosMirrorSession* session;
@end

@implementation DLIosCaptureDelegate
- (void)captureOutput:(AVCaptureOutput*)output
didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
       fromConnection:(AVCaptureConnection*)connection {
    (void)output;
    (void)connection;
    if (!self.session || !sampleBuffer) return;

    CVImageBufferRef imgBuf = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!imgBuf) return;
    if (CVPixelBufferLockBaseAddress(imgBuf, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        return;
    }
    const auto* base = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(imgBuf));
    const int w = static_cast<int>(CVPixelBufferGetWidth(imgBuf));
    const int h = static_cast<int>(CVPixelBufferGetHeight(imgBuf));
    const int bpr = static_cast<int>(CVPixelBufferGetBytesPerRow(imgBuf));
    if (base && w > 0 && h > 0 && bpr >= w * 4) {
        self.session->handleCapturedBgraFrame(base, w, h, bpr);
    }
    CVPixelBufferUnlockBaseAddress(imgBuf, kCVPixelBufferLock_ReadOnly);
}
@end

namespace dl {

namespace {

void enableCoreMediaIoScreenCaptureOnce() {
    static std::once_flag once;
    std::call_once(once, []() {
        CMIOObjectPropertyAddress allowScreenAddr = {
            kCMIOHardwarePropertyAllowScreenCaptureDevices,
            kCMIOObjectPropertyScopeGlobal,
            kCMIOObjectPropertyElementMain
        };
        UInt32 allowScreen = 1;
        CMIOObjectSetPropertyData(kCMIOObjectSystemObject, &allowScreenAddr, 0, nullptr,
                                  sizeof(allowScreen), &allowScreen);

        // Disable wireless screen capture discovery so USB stays deterministic
        CMIOObjectPropertyAddress allowWirelessAddr = {
            kCMIOHardwarePropertyAllowWirelessScreenCaptureDevices,
            kCMIOObjectPropertyScopeGlobal,
            kCMIOObjectPropertyElementMain
        };
        UInt32 allowWireless = 0;
        CMIOObjectSetPropertyData(kCMIOObjectSystemObject, &allowWirelessAddr, 0, nullptr,
                                  sizeof(allowWireless), &allowWireless);
    });
}

QSize computeScaledEvenSize(int w, int h, int maxEdge) {
    const int longest = std::max(w, h);
    if (longest <= maxEdge) {
        return QSize(w, h);
    }
    const double scale = static_cast<double>(maxEdge) / static_cast<double>(longest);
    int sw = std::max(2, static_cast<int>(std::lround(w * scale)) & ~1);
    int sh = std::max(2, static_cast<int>(std::lround(h * scale)) & ~1);
    return QSize(sw, sh);
}

QString normalizeIdForCompare(const QString& s) {
    QString out;
    out.reserve(s.size());
    for (QChar c : s) {
        if (c.isLetterOrNumber()) out.append(c.toLower());
    }
    return out;
}

} // namespace

struct IosMirrorSession::ObjCState {
    AVCaptureSession* captureSession = nil;
    DLIosCaptureDelegate* delegate = nil;
    dispatch_queue_t sampleQueue = nullptr;
};

IosMirrorSession::IosMirrorSession(QObject* parent)
    : QObject(parent),
      m_simBridge(new IosSimulatorBridge()),
      m_objc(new ObjCState()) {}

IosMirrorSession::~IosMirrorSession() {
    stop();
    delete m_simBridge;
    m_simBridge = nullptr;
    delete m_objc;
    m_objc = nullptr;
}

QSize IosMirrorSession::videoSize() const {
    std::lock_guard<std::mutex> lock(m_sizeMutex);
    return m_videoSize;
}

QSize IosMirrorSession::devicePixelSize() const {
    std::lock_guard<std::mutex> lock(m_sizeMutex);
    return m_devicePixelSize;
}

bool IosMirrorSession::isSimulatorHidReady() const {
    return m_simBridge && m_simBridge->isHidReady();
}

bool IosMirrorSession::sendSimulatorTouchRatio(double xRatio, double yRatio, bool down, uint32_t edge) {
    return m_simBridge && m_simBridge->sendTouchRatio(xRatio, yRatio, down, edge);
}

bool IosMirrorSession::sendSimulatorSwipeRatio(double x1, double y1, double x2, double y2, int steps, uint32_t edge) {
    return m_simBridge && m_simBridge->sendSwipeRatio(x1, y1, x2, y2, steps, edge);
}

bool IosMirrorSession::sendSimulatorLeftEdgeBack() {
    return m_simBridge && m_simBridge->sendLeftEdgeBack();
}

bool IosMirrorSession::sendSimulatorHardwareButton(uint32_t buttonCode) {
    return m_simBridge && m_simBridge->sendHardwareButton(buttonCode);
}

bool IosMirrorSession::sendSimulatorKeyUsage(uint32_t hidUsageCode) {
    return m_simBridge && m_simBridge->sendKeyUsage(hidUsageCode);
}

void IosMirrorSession::startPhysicalDevice(const QString& udid) {
    stop();
    if (udid.isEmpty()) {
        emit sessionError(QStringLiteral("启动 iOS 真机投屏失败：UDID 为空"));
        return;
    }
    m_stopRequested.store(false);
    m_startedEmitted.store(false);
    m_lastFrameNs.store(0);
    m_running.store(true);
    m_frameBuffer.clear();

    m_workerThread = std::thread(&IosMirrorSession::physicalWorkerLoop, this, udid);
}

void IosMirrorSession::startSimulator(const QString& udid) {
    stop();
    if (udid.isEmpty()) {
        emit sessionError(QStringLiteral("启动 iOS 模拟器投屏失败：UDID 为空"));
        return;
    }
    m_stopRequested.store(false);
    m_startedEmitted.store(false);
    m_lastFrameNs.store(0);
    m_running.store(true);
    m_frameBuffer.clear();

    m_workerThread = std::thread(&IosMirrorSession::simulatorWorkerLoop, this, udid,
                                 m_simctlPath, m_preferBridge);
}

void IosMirrorSession::stop() {
    m_stopRequested.store(true);
    if (m_simBridge) {
        m_simBridge->stop();
    }
    @autoreleasepool {
        if (m_objc && m_objc->captureSession) {
            [m_objc->captureSession stopRunning];
            m_objc->captureSession = nil;
            m_objc->delegate = nil;
        }
    }
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    m_running.store(false);
}

void IosMirrorSession::handleCapturedBgraFrame(const uint8_t* bgraData, int width, int height, int bytesPerRow) {
    if (!bgraData || width <= 0 || height <= 0 || bytesPerRow < width * 4 || m_stopRequested.load()) {
        return;
    }

    const uint64_t nowNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    const uint64_t prevNs = m_lastFrameNs.load();
    if (prevNs != 0 && (nowNs - prevNs) < 15500000ULL) {
        return;
    }
    m_lastFrameNs.store(nowNs);

    // Emit original pixel size BEFORE scaling so Lookin coordinate mapping stays exact
    bool devSizeChanged = false;
    {
        std::lock_guard<std::mutex> lock(m_sizeMutex);
        if (m_devicePixelSize != QSize(width, height)) {
            m_devicePixelSize = QSize(width, height);
            devSizeChanged = true;
        }
    }
    if (devSizeChanged) {
        emit devicePixelSizeDetected(QSize(width, height));
    }

    const QSize targetSize = computeScaledEvenSize(width, height, kMaxScaledEdge);
    QImage& dst = m_frameBuffer.acquireWriteBuffer(targetSize.width(), targetSize.height());

    if (targetSize.width() == width && targetSize.height() == height) {
        const size_t rowBytes = static_cast<size_t>(width) * 4;
        for (int y = 0; y < height; ++y) {
            std::memcpy(dst.scanLine(y), bgraData + static_cast<size_t>(y) * bytesPerRow, rowBytes);
        }
    } else {
        vImage_Buffer srcBuf{
            const_cast<uint8_t*>(bgraData),
            static_cast<vImagePixelCount>(height),
            static_cast<vImagePixelCount>(width),
            static_cast<size_t>(bytesPerRow),
        };
        vImage_Buffer dstBuf{
            dst.bits(),
            static_cast<vImagePixelCount>(targetSize.height()),
            static_cast<vImagePixelCount>(targetSize.width()),
            static_cast<size_t>(dst.bytesPerLine()),
        };
        const vImage_Error err = vImageScale_ARGB8888(&srcBuf, &dstBuf, nullptr, kvImageNoFlags);
        if (err != kvImageNoError) {
            return;
        }
    }

    m_frameBuffer.commitWriteBuffer();

    bool vidSizeChanged = false;
    {
        std::lock_guard<std::mutex> lock(m_sizeMutex);
        if (m_videoSize != targetSize) {
            m_videoSize = targetSize;
            vidSizeChanged = true;
        }
    }
    if (!m_startedEmitted.exchange(true)) {
        emit sessionStarted(targetSize);
    } else if (vidSizeChanged) {
        emit videoSizeChanged(targetSize);
    }
    emit frameReady();
}

void IosMirrorSession::physicalWorkerLoop(QString udid) {
    enableCoreMediaIoScreenCaptureOnce();

    @autoreleasepool {
        AVAuthorizationStatus auth = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
        if (auth == AVAuthorizationStatusDenied || auth == AVAuthorizationStatusRestricted) {
            emit sessionError(QStringLiteral("未授予相机采集权限（CoreMediaIO），请在系统设置 → 隐私与安全性 → 相机中允许 DroidLens"));
            m_running.store(false);
            emit sessionStopped();
            return;
        }

        const QString targetNorm = normalizeIdForCompare(udid);
        AVCaptureDevice* matched = nil;

        for (int attempt = 0; attempt < 8 && !m_stopRequested.load(); ++attempt) {
            NSArray<AVCaptureDevice*>* muxed = [AVCaptureDevice devicesWithMediaType:AVMediaTypeMuxed];
            for (AVCaptureDevice* dev in muxed) {
                const QString devUid = normalizeIdForCompare(QString::fromNSString(dev.uniqueID));
                if (!targetNorm.isEmpty() && (devUid == targetNorm || devUid.contains(targetNorm) || targetNorm.contains(devUid))) {
                    matched = dev;
                    break;
                }
            }
            if (!matched && muxed.count == 1) {
                matched = muxed.firstObject;
            }
            if (matched) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(240));
        }

        if (!matched) {
            emit sessionError(QStringLiteral("未发现 iOS USB CoreMediaIO 视频流（请确认已解锁设备并信任此电脑）"));
            m_running.store(false);
            emit sessionStopped();
            return;
        }

        NSError* err = nil;
        AVCaptureDeviceInput* input = [AVCaptureDeviceInput deviceInputWithDevice:matched error:&err];
        if (!input) {
            emit sessionError(QStringLiteral("无法打开 iOS 视频输入设备: %1")
                                  .arg(err ? QString::fromNSString(err.localizedDescription) : QStringLiteral("未知错误")));
            m_running.store(false);
            emit sessionStopped();
            return;
        }

        AVCaptureSession* session = [[AVCaptureSession alloc] init];
        AVCaptureVideoDataOutput* output = [[AVCaptureVideoDataOutput alloc] init];
        output.alwaysDiscardsLateVideoFrames = YES;
        output.videoSettings = @{
            (NSString*)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
        };

        DLIosCaptureDelegate* delegate = [[DLIosCaptureDelegate alloc] init];
        delegate.session = this;
        dispatch_queue_t q = dispatch_queue_create("com.droidlens.ios.capture", DISPATCH_QUEUE_SERIAL);
        [output setSampleBufferDelegate:delegate queue:q];

        [session beginConfiguration];
        if ([session canAddInput:input]) [session addInput:input];
        if ([session canAddOutput:output]) [session addOutput:output];
        [session commitConfiguration];

        m_objc->captureSession = session;
        m_objc->delegate = delegate;
        m_objc->sampleQueue = q;

        [session startRunning];

        while (!m_stopRequested.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }

        [session stopRunning];
        m_objc->captureSession = nil;
        m_objc->delegate = nil;
        m_objc->sampleQueue = nullptr;
    }

    m_running.store(false);
    emit sessionStopped();
}

void IosMirrorSession::simulatorWorkerLoop(QString udid, QString simctlPath, bool preferBridge) {
    if (preferBridge) {
        QString bridgeErr;
        const bool started = m_simBridge->start(
            udid,
            [this](const uint8_t* bgra, int w, int h, int bpr) {
                handleCapturedBgraFrame(bgra, w, h, bpr);
            },
            &bridgeErr);
        if (started) {
            while (!m_stopRequested.load() && m_simBridge->isRunning()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(80));
            }
            m_simBridge->stop();
            m_running.store(false);
            emit sessionStopped();
            return;
        }
    }

    // Fallback: simctl io <udid> screenshot --type=jpeg
    if (simctlPath.trimmed().isEmpty()) {
        emit sessionError(QStringLiteral("无法启动模拟器截图降级：未找到 simctl，请安装 Xcode 命令行工具"));
        m_running.store(false);
        emit sessionStopped();
        return;
    }

    int consecutiveFailures = 0;
    const QString tmpFile = QDir::tempPath() + QStringLiteral("/dl_sim_frame_%1.jpeg")
                                                   .arg(QRandomGenerator::global()->generate());

    while (!m_stopRequested.load()) {
        QFile::remove(tmpFile);
        QProcess proc;
        proc.start(simctlPath, {QStringLiteral("io"), udid, QStringLiteral("screenshot"),
                                QStringLiteral("--type=jpeg"), tmpFile});
        if (!proc.waitForStarted(2000)) {
            emit sessionError(QStringLiteral("无法启动 simctl（%1）：请检查 Xcode 与 Command Line Tools 配置")
                                  .arg(proc.errorString()));
            break;
        }
        if (!proc.waitForFinished(5000)) {
            proc.kill();
            proc.waitForFinished(400);
        }

        bool frameOk = false;
        if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0 && QFile::exists(tmpFile)) {
            QImage img(tmpFile);
            if (!img.isNull()) {
                QImage bgra = img.format() == QImage::Format_RGB32
                                  ? img
                                  : img.convertToFormat(QImage::Format_RGB32);
                if (!bgra.isNull()) {
                    handleCapturedBgraFrame(bgra.constBits(), bgra.width(), bgra.height(),
                                            static_cast<int>(bgra.bytesPerLine()));
                    frameOk = true;
                }
            }
        }
        QFile::remove(tmpFile);

        if (frameOk) {
            consecutiveFailures = 0;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        } else {
            ++consecutiveFailures;
            if (consecutiveFailures >= kMaxSimctlFailures) {
                emit sessionError(QStringLiteral("simctl 模拟器截图连续失败 %1 次，已停止").arg(kMaxSimctlFailures));
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
        }
    }

    QFile::remove(tmpFile);
    m_running.store(false);
    emit sessionStopped();
}

} // namespace dl
