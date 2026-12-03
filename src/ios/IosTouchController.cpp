#include "ios/IosTouchController.h"

#include "ios/UsbmuxClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace dl {

namespace {

bool wdaHttpRequest(int deviceId,
                    const QByteArray& method,
                    const QByteArray& path,
                    const QByteArray& jsonBody,
                    int timeoutMs,
                    QJsonObject& outJson,
                    QString* errorOut = nullptr) {
    QString connErr;
    const int fd = UsbmuxClient::connectToDevicePort(deviceId, IosTouchController::kWdaPort, 600, &connErr);
    if (fd < 0) {
        if (errorOut) *errorOut = connErr;
        return false;
    }

    QByteArray req = method + " " + path + " HTTP/1.0\r\n"
                     "Host: localhost:8100\r\n"
                     "Connection: close\r\n";
    if (!jsonBody.isEmpty()) {
        req += "Content-Type: application/json\r\n";
        req += "Content-Length: " + QByteArray::number(jsonBody.size()) + "\r\n";
    }
    req += "\r\n";
    req += jsonBody;

    qsizetype sent = 0;
    while (sent < req.size()) {
        const ssize_t n = ::send(fd, req.constData() + sent, static_cast<size_t>(req.size() - sent), 0);
        if (n > 0) sent += static_cast<qsizetype>(n);
        else if (n < 0 && errno == EINTR) continue;
        else {
            ::close(fd);
            if (errorOut) *errorOut = QStringLiteral("发送 WDA HTTP 请求失败");
            return false;
        }
    }

    QByteArray resp;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    char buf[4096];
    while (resp.size() < 1024 * 1024) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        const int rem = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd { fd, POLLIN, 0 };
        const int pr = ::poll(&pfd, 1, std::max(1, rem));
        if (pr <= 0) break;
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, static_cast<qsizetype>(n));
    }
    ::close(fd);

    const qsizetype sep = resp.indexOf("\r\n\r\n");
    if (sep < 0) {
        if (errorOut) *errorOut = QStringLiteral("WDA HTTP 响应不完整");
        return false;
    }
    const QByteArray statusLine = resp.left(resp.indexOf("\r\n"));
    const QByteArray body = resp.mid(sep + 4).trimmed();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error == QJsonParseError::NoError && doc.isObject()) {
        outJson = doc.object();
    }
    const bool httpOk = statusLine.contains(" 200 ") || statusLine.contains(" 201 ");
    if (!httpOk && errorOut) {
        *errorOut = QStringLiteral("WDA HTTP 状态异常: ") + QString::fromUtf8(statusLine);
    }
    return httpOk;
}

} // namespace

IosTouchController::IosTouchController(QObject* parent)
    : QObject(parent),
      m_segmentTimer(new QTimer(this)),
      m_pool(new QThreadPool(this)),
      m_cancelToken(std::make_shared<std::atomic_bool>(false)) {
    m_pool->setMaxThreadCount(1);
    m_segmentTimer->setInterval(kSegmentIntervalMs);
    connect(m_segmentTimer, &QTimer::timeout, this, &IosTouchController::onSegmentTimer);
}

IosTouchController::~IosTouchController() {
    clearDevice();
    m_pool->waitForDone(1500);
}

int IosTouchController::pixelToPoint(int pixel, int totalPixels, int totalPoints) {
    if (totalPixels <= 0 || totalPoints <= 0) return 0;
    const int pt = qRound((static_cast<double>(pixel) + 0.5) * static_cast<double>(totalPoints) /
                              static_cast<double>(totalPixels) -
                          0.5);
    return std::clamp(pt, 0, totalPoints - 1);
}

QPoint IosTouchController::pixelToPoint(const QPoint& videoPos, const QSize& videoSize, const QSize& screenPoints) {
    const QSize pts = !screenPoints.isEmpty() ? screenPoints : videoSize;
    return QPoint(pixelToPoint(videoPos.x(), videoSize.width(), pts.width()),
                  pixelToPoint(videoPos.y(), videoSize.height(), pts.height()));
}

int IosTouchController::dragThresholdPx(const QSize& videoSize) {
    const int minEdge = std::min(videoSize.width(), videoSize.height());
    return std::max(5, minEdge / 120);
}

void IosTouchController::fitScrollEndpoints(QPoint& startPt, QPoint& endPt, const QSize& screenPoints) {
    if (screenPoints.isEmpty()) return;
    const int padX = std::max(1, screenPoints.width() / 12);
    const int padY = std::max(1, screenPoints.height() / 12);
    const int minX = padX;
    const int maxX = std::max(minX, screenPoints.width() - 1 - padX);
    const int minY = padY;
    const int maxY = std::max(minY, screenPoints.height() - 1 - padY);

    int dx = endPt.x() - startPt.x();
    int dy = endPt.y() - startPt.y();

    startPt.setX(std::clamp(startPt.x(), minX, maxX));
    startPt.setY(std::clamp(startPt.y(), minY, maxY));

    int ex = startPt.x() + dx;
    int ey = startPt.y() + dy;

    if (ex < minX) {
        const int shift = minX - ex;
        startPt.setX(std::clamp(startPt.x() + shift, minX, maxX));
        ex = std::clamp(startPt.x() + dx, minX, maxX);
    } else if (ex > maxX) {
        const int shift = ex - maxX;
        startPt.setX(std::clamp(startPt.x() - shift, minX, maxX));
        ex = std::clamp(startPt.x() + dx, minX, maxX);
    }

    if (ey < minY) {
        const int shift = minY - ey;
        startPt.setY(std::clamp(startPt.y() + shift, minY, maxY));
        ey = std::clamp(startPt.y() + dy, minY, maxY);
    } else if (ey > maxY) {
        const int shift = ey - maxY;
        startPt.setY(std::clamp(startPt.y() - shift, minY, maxY));
        ey = std::clamp(startPt.y() + dy, minY, maxY);
    }

    endPt = QPoint(std::clamp(ex, minX, maxX), std::clamp(ey, minY, maxY));
}

void IosTouchController::setDevice(const QString& udid, const QSize& videoPixelSize) {
    clearDevice();
    m_udid = udid;
    m_videoSize = videoPixelSize;
    m_cancelToken = std::make_shared<std::atomic_bool>(false);
    if (!udid.isEmpty()) {
        GestureCommand prep;
        prep.kind = GestureCommand::Kind::Prepare;
        prep.enqueuedAt = std::chrono::steady_clock::now();
        enqueueCommand(std::move(prep));
    }
}

void IosTouchController::setVideoPixelSize(const QSize& videoPixelSize) {
    if (videoPixelSize.isEmpty()) return;
    const bool rotated = !m_videoSize.isEmpty() &&
                         ((m_videoSize.width() > m_videoSize.height()) !=
                          (videoPixelSize.width() > videoPixelSize.height()));
    m_videoSize = videoPixelSize;
    if (rotated) {
        handlePointerCancel();
        if (!m_screenPoints.isEmpty()) {
            const bool ptsLandscape = m_screenPoints.width() > m_screenPoints.height();
            const bool vidLandscape = m_videoSize.width() > m_videoSize.height();
            if (ptsLandscape != vidLandscape) {
                m_screenPoints.transpose();
            }
        }
    }
}

void IosTouchController::clearDevice() {
    m_segmentTimer->stop();
    m_pointerActive = false;
    m_dragStarted = false;
    m_queue.clear();
    m_udid.clear();
    m_wdaSessionId.clear();
    m_screenPoints = {};
    if (m_cancelToken) {
        m_cancelToken->store(true);
    }
}

void IosTouchController::handlePointerDown(const QPoint& videoPos) {
    if (m_udid.isEmpty() || m_videoSize.isEmpty()) return;
    m_pointerActive = true;
    m_dragStarted = false;
    ++m_activeDragId;
    m_downPixelPos = videoPos;
    m_lastPixelPos = videoPos;
    m_lastSegmentPt = pixelToPoint(videoPos, m_videoSize, m_screenPoints);
    m_downTime = std::chrono::steady_clock::now();
    m_lastSegmentTime = m_downTime;

    if (m_segmentedDragging) {
        m_segmentTimer->start();
    }
}

void IosTouchController::handlePointerMove(const QPoint& videoPos) {
    if (!m_pointerActive) return;
    m_lastPixelPos = videoPos;
    if (!m_dragStarted) {
        const QPoint delta = videoPos - m_downPixelPos;
        const int thresh = dragThresholdPx(m_videoSize);
        if (std::abs(delta.x()) >= thresh || std::abs(delta.y()) >= thresh) {
            m_dragStarted = true;
        }
    }
}

void IosTouchController::onSegmentTimer() {
    if (!m_pointerActive || !m_segmentedDragging || !m_dragStarted) return;
    const QPoint curPt = pixelToPoint(m_lastPixelPos, m_videoSize, m_screenPoints);
    if (curPt == m_lastSegmentPt) return;

    const auto now = std::chrono::steady_clock::now();
    const int elapsed = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastSegmentTime).count());

    GestureCommand cmd;
    cmd.kind = GestureCommand::Kind::DragSegment;
    cmd.startPt = m_lastSegmentPt;
    cmd.endPt = curPt;
    cmd.durationMs = std::clamp(elapsed, 40, 80);
    cmd.dragId = m_activeDragId;
    cmd.enqueuedAt = now;

    m_lastSegmentPt = curPt;
    m_lastSegmentTime = now;
    enqueueCommand(std::move(cmd));
}

void IosTouchController::handlePointerUp(const QPoint& videoPos) {
    if (!m_pointerActive) return;
    m_segmentTimer->stop();
    m_lastPixelPos = videoPos;
    m_pointerActive = false;

    const QPoint downPt = pixelToPoint(m_downPixelPos, m_videoSize, m_screenPoints);
    const QPoint upPt = pixelToPoint(videoPos, m_videoSize, m_screenPoints);
    const auto now = std::chrono::steady_clock::now();

    if (!m_dragStarted) {
        // Check once more if final release exceeded drag threshold
        const QPoint delta = videoPos - m_downPixelPos;
        const int thresh = dragThresholdPx(m_videoSize);
        if (std::abs(delta.x()) >= thresh || std::abs(delta.y()) >= thresh) {
            m_dragStarted = true;
        }
    }

    if (!m_dragStarted) {
        GestureCommand tap;
        tap.kind = GestureCommand::Kind::Tap;
        tap.startPt = upPt;
        tap.endPt = upPt;
        tap.durationMs = 40;
        tap.enqueuedAt = now;
        enqueueCommand(std::move(tap));
        return;
    }

    if (m_segmentedDragging) {
        if (upPt != m_lastSegmentPt) {
            const int elapsed = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastSegmentTime).count());
            GestureCommand seg;
            seg.kind = GestureCommand::Kind::DragSegment;
            seg.startPt = m_lastSegmentPt;
            seg.endPt = upPt;
            seg.durationMs = std::clamp(elapsed, 40, 80);
            seg.dragId = m_activeDragId;
            seg.enqueuedAt = now;
            enqueueCommand(std::move(seg));
        }
        // If user dragged out and reversed back to start point, never degenerate into tap
        return;
    }

    // Full gesture mode: drop if start == end (drag reversal back to origin must NOT tap!)
    if (downPt == upPt) {
        return;
    }
    const int totalMs = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - m_downTime).count());
    GestureCommand swipe;
    swipe.kind = GestureCommand::Kind::Discrete;
    swipe.startPt = downPt;
    swipe.endPt = upPt;
    swipe.durationMs = std::clamp(totalMs, 50, 1500);
    swipe.enqueuedAt = now;
    enqueueCommand(std::move(swipe));
}

void IosTouchController::handlePointerCancel() {
    m_segmentTimer->stop();
    m_pointerActive = false;
    m_dragStarted = false;
}

void IosTouchController::handleWheel(const QPoint& videoPos, double deltaX, double deltaY) {
    if (m_udid.isEmpty() || m_videoSize.isEmpty()) return;
    const QSize pts = !m_screenPoints.isEmpty() ? m_screenPoints : m_videoSize;
    QPoint startPt = pixelToPoint(videoPos, m_videoSize, pts);

    const int dx = static_cast<int>(std::lround(std::clamp(deltaX, -1.0, 1.0) * pts.width() * 0.6));
    const int dy = static_cast<int>(std::lround(std::clamp(deltaY, -1.0, 1.0) * pts.height() * 0.6));
    if (dx == 0 && dy == 0) return;

    QPoint endPt(startPt.x() + dx, startPt.y() + dy);
    fitScrollEndpoints(startPt, endPt, pts);
    if (startPt == endPt) return;

    GestureCommand cmd;
    cmd.kind = GestureCommand::Kind::Wheel;
    cmd.startPt = startPt;
    cmd.endPt = endPt;
    cmd.durationMs = 80;
    cmd.enqueuedAt = std::chrono::steady_clock::now();
    enqueueCommand(std::move(cmd));
}

void IosTouchController::sendHomeButton() {
    if (m_udid.isEmpty()) return;
    GestureCommand cmd;
    cmd.kind = GestureCommand::Kind::Home;
    cmd.enqueuedAt = std::chrono::steady_clock::now();
    enqueueCommand(std::move(cmd));
}

void IosTouchController::sendLockButton() {
    if (m_udid.isEmpty()) return;
    GestureCommand cmd;
    cmd.kind = GestureCommand::Kind::Lock;
    cmd.enqueuedAt = std::chrono::steady_clock::now();
    enqueueCommand(std::move(cmd));
}

void IosTouchController::sendText(const QString& text) {
    if (m_udid.isEmpty() || text.isEmpty()) return;
    GestureCommand cmd;
    cmd.kind = GestureCommand::Kind::InputText;
    cmd.text = text;
    cmd.enqueuedAt = std::chrono::steady_clock::now();
    enqueueCommand(std::move(cmd));
}

void IosTouchController::enqueueCommand(GestureCommand cmd) {
    // Drop non-tap gesture where start == end
    if ((cmd.kind == GestureCommand::Kind::DragSegment ||
         cmd.kind == GestureCommand::Kind::Discrete ||
         cmd.kind == GestureCommand::Kind::Wheel) &&
        cmd.startPt == cmd.endPt) {
        return;
    }

    // Prepare always has highest priority at front
    if (cmd.kind == GestureCommand::Kind::Prepare) {
        if (!m_queue.empty() && m_queue.front().kind == GestureCommand::Kind::Prepare) {
            return;
        }
        m_queue.push_front(std::move(cmd));
        dispatchNext();
        return;
    }

    // Coalesce with tail if same dragId DragSegment or consecutive Wheel
    if (!m_queue.empty()) {
        GestureCommand& back = m_queue.back();
        if (cmd.kind == GestureCommand::Kind::DragSegment &&
            back.kind == GestureCommand::Kind::DragSegment &&
            back.dragId == cmd.dragId) {
            back.endPt = cmd.endPt;
            back.durationMs = std::clamp(back.durationMs + cmd.durationMs, 40, 80);
            back.enqueuedAt = cmd.enqueuedAt;
            if (back.startPt == back.endPt) {
                m_queue.pop_back();
            }
            dispatchNext();
            return;
        }
        if (cmd.kind == GestureCommand::Kind::Wheel &&
            back.kind == GestureCommand::Kind::Wheel) {
            const QPoint netDelta = (back.endPt - back.startPt) + (cmd.endPt - cmd.startPt);
            QPoint mergedStart = back.startPt;
            QPoint mergedEnd = mergedStart + netDelta;
            const QSize pts = !m_screenPoints.isEmpty() ? m_screenPoints : m_videoSize;
            fitScrollEndpoints(mergedStart, mergedEnd, pts);
            if (mergedStart == mergedEnd || (netDelta.x() == 0 && netDelta.y() == 0)) {
                m_queue.pop_back();
            } else {
                back.startPt = mergedStart;
                back.endPt = mergedEnd;
                back.durationMs = 80;
                back.enqueuedAt = cmd.enqueuedAt;
            }
            dispatchNext();
            return;
        }
    }

    while (static_cast<int>(m_queue.size()) >= kMaxPendingQueue) {
        // Keep Prepare if at front
        if (m_queue.front().kind == GestureCommand::Kind::Prepare && m_queue.size() > 1) {
            m_queue.erase(m_queue.begin() + 1);
        } else {
            m_queue.pop_front();
        }
    }
    m_queue.push_back(std::move(cmd));
    dispatchNext();
}

void IosTouchController::dispatchNext() {
    if (m_busy || m_queue.empty() || m_udid.isEmpty()) return;

    const auto now = std::chrono::steady_clock::now();
    while (!m_queue.empty()) {
        const auto& front = m_queue.front();
        if (front.kind != GestureCommand::Kind::Prepare) {
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   now - front.enqueuedAt)
                                   .count();
            if (ageMs > kCommandTtlMs) {
                m_queue.pop_front();
                continue;
            }
        }
        break;
    }
    if (m_queue.empty()) return;

    GestureCommand cmd = std::move(m_queue.front());
    m_queue.pop_front();
    m_busy = true;

    const QString udid = m_udid;
    const QSize vidSize = m_videoSize;
    const QString sid = m_wdaSessionId;
    const auto token = m_cancelToken;
    const TransportHook hook = m_transportHook;
    QPointer<IosTouchController> guard(this);

    class WorkerTask : public QRunnable {
    public:
        std::function<void()> fn;
        void run() override { fn(); }
    };

    auto* task = new WorkerTask();
    task->setAutoDelete(true);
    task->fn = [guard, this, cmd, udid, vidSize, sid, token, hook]() {
        TransportResult res;
        if (!token->load()) {
            if (hook) {
                res = hook(cmd);
            } else {
                res = executeOverWdaHttp(cmd, udid, vidSize, sid, token);
            }
        }
        if (!guard || token->load()) {
            if (guard) {
                QMetaObject::invokeMethod(
                    guard.data(),
                    [guard]() {
                        if (!guard) return;
                        guard->m_busy = false;
                        guard->dispatchNext();
                    },
                    Qt::QueuedConnection);
            }
            return;
        }
        QMetaObject::invokeMethod(
            guard.data(),
            [guard, cmdKind = cmd.kind, res]() {
                if (!guard) return;
                guard->m_busy = false;
                if (res.ok) {
                    if (!res.sessionId.isEmpty()) {
                        guard->m_wdaSessionId = res.sessionId;
                    }
                    if (!res.screenPoints.isEmpty()) {
                        guard->m_screenPoints = res.screenPoints;
                        if (cmdKind == GestureCommand::Kind::Prepare) {
                            emit guard->wdaReady(res.screenPoints);
                        }
                    }
                } else if (!res.error.isEmpty()) {
                    emit guard->touchError(res.error);
                }
                guard->dispatchNext();
            },
            Qt::QueuedConnection);
    };
    m_pool->start(task);
}

IosTouchController::TransportResult IosTouchController::executeOverWdaHttp(
    const GestureCommand& cmd,
    const QString& udid,
    const QSize& videoSize,
    const QString& existingSessionId,
    const std::shared_ptr<std::atomic_bool>& cancelToken) {
    TransportResult out;
    if (cancelToken && cancelToken->load()) return out;

    QString err;
    const int devId = UsbmuxClient::findDeviceIdByUdid(udid, &err);
    if (devId < 0) {
        out.error = err;
        return out;
    }

    QString sid = existingSessionId;
    if (cmd.kind == GestureCommand::Kind::Prepare || sid.isEmpty()) {
        QJsonObject statusObj;
        if (!wdaHttpRequest(devId, "GET", "/status", {}, 1500, statusObj, &err)) {
            out.error = QStringLiteral("未检测到设备 8100 端口 WebDriverAgent: ") + err;
            return out;
        }
        sid = statusObj.value(QStringLiteral("sessionId")).toString();

        if (sid.isEmpty()) {
            QJsonObject alwaysMatch;
            alwaysMatch.insert(QStringLiteral("waitForIdleTimeout"), 0);
            alwaysMatch.insert(QStringLiteral("shouldTerminateApp"), false);
            QJsonObject caps;
            caps.insert(QStringLiteral("alwaysMatch"), alwaysMatch);
            QJsonObject body;
            body.insert(QStringLiteral("capabilities"), caps);

            QJsonObject sessObj;
            if (!wdaHttpRequest(devId, "POST", "/session",
                                QJsonDocument(body).toJson(QJsonDocument::Compact), 2500, sessObj, &err)) {
                out.error = QStringLiteral("创建 WDA 会话失败: ") + err;
                return out;
            }
            sid = sessObj.value(QStringLiteral("sessionId")).toString();
            if (sid.isEmpty()) {
                sid = sessObj.value(QStringLiteral("value")).toObject().value(QStringLiteral("sessionId")).toString();
            }
        }

        if (!sid.isEmpty()) {
            QJsonObject settings;
            settings.insert(QStringLiteral("waitForIdleTimeout"), 0);
            settings.insert(QStringLiteral("animationCoolOffTimeout"), 0);
            QJsonObject wrap;
            wrap.insert(QStringLiteral("settings"), settings);
            QJsonObject dummy;
            wdaHttpRequest(devId, "POST",
                           QByteArray("/session/") + sid.toUtf8() + "/appium/settings",
                           QJsonDocument(wrap).toJson(QJsonDocument::Compact), 1500, dummy);
        }

        QJsonObject scrObj;
        if (wdaHttpRequest(devId, "GET", "/wda/screen", {}, 1500, scrObj)) {
            const QJsonObject v = scrObj.value(QStringLiteral("value")).toObject();
            QSize pts(v.value(QStringLiteral("width")).toInt(0),
                      v.value(QStringLiteral("height")).toInt(0));
            if (!pts.isEmpty() && !videoSize.isEmpty()) {
                const bool ptsLand = pts.width() > pts.height();
                const bool vidLand = videoSize.width() > videoSize.height();
                if (ptsLand != vidLand) {
                    pts.transpose();
                }
            }
            out.screenPoints = pts;
        }
        out.sessionId = sid;
        if (cmd.kind == GestureCommand::Kind::Prepare) {
            out.ok = !sid.isEmpty();
            return out;
        }
    }

    if (sid.isEmpty()) {
        out.error = QStringLiteral("WDA 会话未就绪");
        return out;
    }

    const QByteArray prefix = QByteArray("/session/") + sid.toUtf8();
    QJsonObject resp;
    switch (cmd.kind) {
    case GestureCommand::Kind::Tap: {
        QJsonObject body;
        body.insert(QStringLiteral("x"), cmd.startPt.x());
        body.insert(QStringLiteral("y"), cmd.startPt.y());
        out.ok = wdaHttpRequest(devId, "POST", prefix + "/wda/tap/0",
                                QJsonDocument(body).toJson(QJsonDocument::Compact), 1500, resp, &err);
        break;
    }
    case GestureCommand::Kind::DragSegment:
    case GestureCommand::Kind::Discrete:
    case GestureCommand::Kind::Wheel: {
        QJsonObject body;
        body.insert(QStringLiteral("fromX"), cmd.startPt.x());
        body.insert(QStringLiteral("fromY"), cmd.startPt.y());
        body.insert(QStringLiteral("toX"), cmd.endPt.x());
        body.insert(QStringLiteral("toY"), cmd.endPt.y());
        body.insert(QStringLiteral("duration"), static_cast<double>(cmd.durationMs) / 1000.0);
        out.ok = wdaHttpRequest(devId, "POST", prefix + "/wda/dragfromtoforduration",
                                QJsonDocument(body).toJson(QJsonDocument::Compact), 2500, resp, &err);
        break;
    }
    case GestureCommand::Kind::Home:
        out.ok = wdaHttpRequest(devId, "POST", "/wda/homescreen", "{}", 1500, resp, &err);
        break;
    case GestureCommand::Kind::Lock:
        out.ok = wdaHttpRequest(devId, "POST", prefix + "/wda/lock", "{}", 1500, resp, &err);
        break;
    case GestureCommand::Kind::InputText: {
        QJsonArray chars;
        for (QChar c : cmd.text) chars.append(QString(c));
        QJsonObject body;
        body.insert(QStringLiteral("value"), chars);
        out.ok = wdaHttpRequest(devId, "POST", prefix + "/wda/keys",
                                QJsonDocument(body).toJson(QJsonDocument::Compact), 2000, resp, &err);
        break;
    }
    case GestureCommand::Kind::Prepare:
        out.ok = true;
        break;
    }

    out.sessionId = sid;
    if (!out.ok) out.error = err;
    return out;
}

} // namespace dl
