#pragma once

#include "scrcpy/FrameBuffer.h"

#include <QObject>
#include <QSize>
#include <QString>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

namespace dl {

class IosSimulatorBridge;

class IosMirrorSession : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxScaledEdge = 1280;
    static constexpr int kMaxSimctlFailures = 8;

    explicit IosMirrorSession(QObject* parent = nullptr);
    ~IosMirrorSession() override;

    void setSimctlPath(const QString& path) { m_simctlPath = path; }
    void setPreferSimulatorBridge(bool prefer) { m_preferBridge = prefer; }

    void startPhysicalDevice(const QString& udid);
    void startSimulator(const QString& udid);
    void stop();

    bool isRunning() const { return m_running.load(); }
    bool isSimulatorHidReady() const;

    LatestFrameBuffer& frameBuffer() { return m_frameBuffer; }
    QSize videoSize() const;
    QSize devicePixelSize() const;

    bool sendSimulatorTouchRatio(double xRatio, double yRatio, bool down, uint32_t edge = 0);
    bool sendSimulatorSwipeRatio(double x1, double y1, double x2, double y2, int steps = 12, uint32_t edge = 0);
    bool sendSimulatorLeftEdgeBack();
    bool sendSimulatorHardwareButton(uint32_t buttonCode);
    bool sendSimulatorKeyUsage(uint32_t hidUsageCode);

    // Internal/testable pixel frame entry point
    void handleCapturedBgraFrame(const uint8_t* bgraData, int width, int height, int bytesPerRow);

signals:
    void sessionStarted(const QSize& videoSize);
    void videoSizeChanged(const QSize& videoSize);
    void devicePixelSizeDetected(const QSize& pixelSize);
    void frameReady();
    void sessionError(const QString& error);
    void sessionStopped();

private:
    struct ObjCState;

    void physicalWorkerLoop(QString udid);
    void simulatorWorkerLoop(QString udid, QString simctlPath, bool preferBridge);

    QString m_simctlPath;
    bool m_preferBridge = true;

    LatestFrameBuffer m_frameBuffer;
    std::atomic_bool m_running{false};
    std::atomic_bool m_stopRequested{false};
    std::atomic_bool m_startedEmitted{false};
    std::atomic<uint64_t> m_lastFrameNs{0};

    mutable std::mutex m_sizeMutex;
    QSize m_videoSize;
    QSize m_devicePixelSize;

    IosSimulatorBridge* m_simBridge = nullptr;
    ObjCState* m_objc = nullptr;
    std::thread m_workerThread;
};

} // namespace dl
