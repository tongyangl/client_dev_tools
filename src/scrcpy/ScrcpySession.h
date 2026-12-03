#pragma once

#include "scrcpy/FrameBuffer.h"
#include "scrcpy/ScrcpyProtocol.h"

#include <QObject>
#include <QSize>
#include <QString>

#include <atomic>
#include <mutex>
#include <thread>

namespace dl {

class ScrcpySession : public QObject {
    Q_OBJECT
public:
    explicit ScrcpySession(QObject* parent = nullptr);
    ~ScrcpySession() override;

    void setTools(const QString& adbPath, const QString& serverPath, const QString& serverVersion = {});
    void setVideoConfig(int maxSize, int bitRate, int maxFps);

    void start(const QString& serial);
    void stop();
    bool isRunning() const { return m_running.load(); }

    LatestFrameBuffer& frameBuffer() { return m_frameBuffer; }
    QSize videoSize() const;

    bool sendTouchEvent(uint8_t action, int x, int y, uint16_t width, uint16_t height,
                        uint64_t pointerId = 0xFFFFFFFFFFFFFFFFULL);
    bool sendKeyEvent(uint8_t action, int32_t keyCode, int32_t repeat = 0, int32_t metaState = 0);
    bool sendInjectText(const QString& text);
    bool sendScrollEvent(int x, int y, uint16_t width, uint16_t height, double hScroll, double vScroll);
    bool sendBackOrScreenOn(uint8_t action);
    bool requestClipboard(ScrcpyCopyKey copyKey = ScrcpyCopyKey::None);
    uint64_t setDeviceClipboard(const QString& text, bool paste = false);

signals:
    void sessionStarted(const QString& deviceName, const QSize& videoSize, bool hwAccelerated);
    void videoSizeChanged(const QSize& videoSize);
    void frameReady();
    void deviceClipboardChanged(const QString& text);
    void clipboardAckReceived(uint64_t sequence);
    void sessionError(const QString& error);
    void sessionStopped();

private:
    void workerLoop(QString serial, QString adbPath, QString serverPath, QString version,
                    int maxSize, int bitRate, int maxFps);
    void controlRecvLoop(int controlFd);
    bool sendControlPacket(const QByteArray& packet);
    void closeSockets();

    QString m_adbPath;
    QString m_serverPath;
    QString m_serverVersion;
    int m_maxSize = 1280;
    int m_bitRate = 8000000;
    int m_maxFps = 60;

    LatestFrameBuffer m_frameBuffer;
    std::atomic_bool m_running{false};
    std::atomic_bool m_stopRequested{false};
    std::atomic<uint64_t> m_clipSeq{1};

    mutable std::mutex m_sizeMutex;
    QSize m_videoSize;

    std::mutex m_controlWriteMutex;
    std::atomic<int> m_videoFd{-1};
    std::atomic<int> m_controlFd{-1};

    std::thread m_workerThread;
};

} // namespace dl
