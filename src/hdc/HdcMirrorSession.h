#pragma once

#include "scrcpy/FrameBuffer.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSize>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace dl {

class HdcMirrorSession : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kRpcHeader = "_uitestkit_rpc_message_head_";
    static constexpr const char* kRpcTail = "_uitestkit_rpc_message_tail_";
    static constexpr const char* kHypiumModule = "com.ohos.devicetest.hypiumApiHelper";
    static constexpr qsizetype kMaxNoiseDiscardBytes = 2 * 1024 * 1024;
    static constexpr qsizetype kMaxStopDrainBytes = 8 * 1024 * 1024;
    static constexpr size_t kMaxControlQueueSize = 24;

    struct ControlAction {
        enum class Kind {
            TouchDown,
            TouchMove,
            TouchUp,
            Click,
            Swipe,
            KeyBack,
            KeyHome,
            KeyRecent,
            TriggerKey,
        };
        Kind kind = Kind::Click;
        int x = 0;
        int y = 0;
        int x2 = 0;
        int y2 = 0;
        int keyCode = 0;
        int speed = 1200;
    };

    struct StopDrainState {
        bool inJpeg = false;
        bool prevWasFF = false;
        qsizetype drainedBytes = 0;
        QByteArray jsonLineAccum;
        bool gotStopTrue = false;
        bool fusedOverflow = false;
    };

    explicit HdcMirrorSession(QObject* parent = nullptr);
    ~HdcMirrorSession() override;

    void setHdcPath(const QString& path) { m_hdcPath = path; }
    void start(const QString& target);
    void stop();

    bool isRunning() const { return m_running.load(); }
    bool isStreamingMode() const { return m_streamingMode.load(); }
    bool isControlReady() const { return m_controlReady.load(); }

    LatestFrameBuffer& frameBuffer() { return m_frameBuffer; }
    QSize videoSize() const;

    // Input dispatch (goes to 8012 control channel when ready)
    bool enqueueTouchDown(int x, int y);
    bool enqueueTouchMove(int x, int y);
    bool enqueueTouchUp(int x, int y);
    bool enqueueClick(int x, int y);
    bool enqueueSwipe(int x1, int y1, int x2, int y2, int speed = 1200);
    bool enqueuePressBack();
    bool enqueuePressHome();
    bool enqueuePressRecent();
    bool enqueueTriggerKey(int keyCode);

    // Pure protocol helpers (unit-tested directly)
    static QByteArray encodeRpcMessage(uint32_t sessionId, const QJsonObject& payload);
    static QJsonObject buildHypiumApiRequest(const QString& api,
                                             const QString& callerObj,
                                             const QJsonArray& params = {});
    static QJsonObject buildCaptureRequest(const QString& api);
    static QJsonObject buildGestureRequest(const QString& api, const QJsonObject& params = {});

    static bool extractLatestJpegFrame(QByteArray& buffer, QByteArray& outJpeg);
    static bool consumeStopCaptureChunk(StopDrainState& state,
                                        const QByteArray& chunk,
                                        uint32_t stopSessionId = 0,
                                        uint32_t startSessionId = 0,
                                        qsizetype maxDrainBytes = kMaxStopDrainBytes);

signals:
    void sessionStarted(const QSize& videoSize, bool streamingMode);
    void videoSizeChanged(const QSize& videoSize);
    void displayMetricsDetected(const QSize& displaySize, int densityDpi);
    void frameReady();
    void sessionError(const QString& error);
    void sessionStopped();

private:
    void workerLoop(QString target, QString hdcPath);
    void controlWorkerLoop(uint16_t localPort, std::shared_ptr<std::atomic_bool> ctrlStop);
    bool enqueueControl(const ControlAction& action);
    bool commitJpegToFrameBuffer(const QByteArray& jpegBytes);
    bool runSnapshotFallback(const QString& target, const QString& hdcPath,
                             std::chrono::steady_clock::time_point& nextRetry8012);

    QString m_hdcPath;
    LatestFrameBuffer m_frameBuffer;

    std::atomic_bool m_running{false};
    std::atomic_bool m_stopRequested{false};
    std::atomic_bool m_streamingMode{false};
    std::atomic_bool m_controlReady{false};
    std::atomic<uint32_t> m_nextSessionId{1};

    mutable std::mutex m_sizeMutex;
    QSize m_videoSize;

    std::mutex m_ctrlMutex;
    std::condition_variable m_ctrlCv;
    std::deque<ControlAction> m_ctrlQueue;

    std::thread m_workerThread;
};

} // namespace dl
