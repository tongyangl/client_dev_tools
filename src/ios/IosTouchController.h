#pragma once

#include <QObject>
#include <QPoint>
#include <QSize>
#include <QString>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>

class QThreadPool;
class QTimer;

namespace dl {

class IosTouchController : public QObject {
    Q_OBJECT
public:
    static constexpr uint16_t kWdaPort = 8100;
    static constexpr int kSegmentIntervalMs = 80;
    static constexpr int kMaxPendingQueue = 3;
    static constexpr int kCommandTtlMs = 1200;

    struct GestureCommand {
        enum class Kind {
            Prepare,
            Tap,
            DragSegment,
            Discrete,
            Wheel,
            Home,
            Lock,
            InputText,
        };

        Kind kind = Kind::Tap;
        QPoint startPt;
        QPoint endPt;
        int durationMs = 60;
        QString text;
        uint64_t dragId = 0;
        std::chrono::steady_clock::time_point enqueuedAt;
    };

    // Optional transport hook for deterministic unit testing without live WDA
    struct TransportResult {
        bool ok = false;
        QSize screenPoints;
        QString sessionId;
        QString error;
    };
    using TransportHook = std::function<TransportResult(const GestureCommand& cmd)>;

    explicit IosTouchController(QObject* parent = nullptr);
    ~IosTouchController() override;

    void setDevice(const QString& udid, const QSize& videoPixelSize);
    void setVideoPixelSize(const QSize& videoPixelSize);
    void clearDevice();

    void setSegmentedDragging(bool enabled) { m_segmentedDragging = enabled; }
    bool segmentedDragging() const { return m_segmentedDragging; }

    void setTransportHook(TransportHook hook) { m_transportHook = std::move(hook); }
    void setScreenPointsForTest(const QSize& screenPoints) { m_screenPoints = screenPoints; }
    QSize screenPoints() const { return m_screenPoints; }

    // Pointer / wheel / action API (pixel coordinates in video space)
    void handlePointerDown(const QPoint& videoPos);
    void handlePointerMove(const QPoint& videoPos);
    void handlePointerUp(const QPoint& videoPos);
    void handlePointerCancel();
    void handleWheel(const QPoint& videoPos, double deltaX, double deltaY);
    void sendHomeButton();
    void sendLockButton();
    void sendText(const QString& text);

    // Pure math helpers (unit-tested directly)
    static int pixelToPoint(int pixel, int totalPixels, int totalPoints);
    static QPoint pixelToPoint(const QPoint& videoPos, const QSize& videoSize, const QSize& screenPoints);
    static int dragThresholdPx(const QSize& videoSize);
    static void fitScrollEndpoints(QPoint& startPt, QPoint& endPt, const QSize& screenPoints);

signals:
    void wdaReady(const QSize& screenPoints);
    void touchError(const QString& error);

private slots:
    void onSegmentTimer();

private:
    void enqueueCommand(GestureCommand cmd);
    void dispatchNext();
    TransportResult executeOverWdaHttp(const GestureCommand& cmd,
                                       const QString& udid,
                                       const QSize& videoSize,
                                       const QString& existingSessionId,
                                       const std::shared_ptr<std::atomic_bool>& cancelToken);

    QString m_udid;
    QSize m_videoSize;
    QSize m_screenPoints;
    QString m_wdaSessionId;
    bool m_segmentedDragging = true;

    bool m_pointerActive = false;
    bool m_dragStarted = false;
    uint64_t m_activeDragId = 0;
    QPoint m_downPixelPos;
    QPoint m_lastPixelPos;
    QPoint m_lastSegmentPt;
    std::chrono::steady_clock::time_point m_downTime;
    std::chrono::steady_clock::time_point m_lastSegmentTime;

    QTimer* m_segmentTimer = nullptr;
    QThreadPool* m_pool = nullptr;
    bool m_busy = false;
    std::deque<GestureCommand> m_queue;
    std::shared_ptr<std::atomic_bool> m_cancelToken;
    TransportHook m_transportHook;
};

} // namespace dl
