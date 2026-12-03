#include "hdc/HdcMirrorSession.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QtEndian>

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace dl {

namespace {

uint16_t allocateFreeLocalPort() {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return 28012;
    struct sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    uint16_t port = 28012;
    if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
        socklen_t len = sizeof(addr);
        if (::getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) == 0) {
            port = ntohs(addr.sin_port);
        }
    }
    ::close(fd);
    return port != 0 ? port : 28012;
}

bool runBlockingHdc(const QString& hdcPath, const QStringList& args, int timeoutMs,
                    QString* stdoutOut = nullptr) {
    QProcess proc;
    proc.start(hdcPath, args);
    if (!proc.waitForStarted(1500)) return false;
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(400);
        return false;
    }
    if (stdoutOut) *stdoutOut = QString::fromUtf8(proc.readAllStandardOutput());
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

int connectTcpLocal(uint16_t port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    struct sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool sendAllTcp(int fd, const QByteArray& data) {
    qsizetype sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(fd, data.constData() + sent,
                                 static_cast<size_t>(data.size() - sent), 0);
        if (n > 0) {
            sent += static_cast<qsizetype>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

bool readJsonLineTcp(int fd, int timeoutMs, QJsonObject& outObj, QByteArray* leftover = nullptr) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    QByteArray buf;
    if (leftover && !leftover->isEmpty()) {
        buf = *leftover;
        leftover->clear();
    }

    char tmp[4096];
    while (true) {
        const qsizetype nl = buf.indexOf('\n');
        if (nl >= 0) {
            const QByteArray line = buf.left(nl).trimmed();
            if (leftover && nl + 1 < buf.size()) {
                *leftover = buf.mid(nl + 1);
            }
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
            if (pe.error == QJsonParseError::NoError && doc.isObject()) {
                outObj = doc.object();
                return true;
            }
            buf.remove(0, nl + 1);
            continue;
        }
        if (buf.size() > 65536) {
            return false;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const int remMs = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());

        struct pollfd pfd { fd, POLLIN, 0 };
        const int pr = ::poll(&pfd, 1, std::max(1, remMs));
        if (pr <= 0) return false;
        const ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
        if (n <= 0) return false;
        buf.append(tmp, static_cast<qsizetype>(n));
    }
}

bool isJsonStopTrue(const QByteArray& line, uint32_t stopSessionId, uint32_t startSessionId) {
    const QByteArray trimmed = line.trimmed();
    if (!trimmed.startsWith('{') || !trimmed.endsWith('}')) return false;

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const QJsonObject obj = doc.object();

    // Ignore late startCaptureScreen ACK
    const QString method = obj.value(QStringLiteral("method")).toString();
    if (method.contains(QStringLiteral("startCaptureScreen"), Qt::CaseInsensitive)) {
        return false;
    }
    if (startSessionId != 0 && obj.contains(QStringLiteral("session_id"))) {
        const uint32_t sid = static_cast<uint32_t>(obj.value(QStringLiteral("session_id")).toDouble(0));
        if (sid == startSessionId && sid != stopSessionId) {
            return false;
        }
    }
    if (stopSessionId != 0 && obj.contains(QStringLiteral("session_id"))) {
        const uint32_t sid = static_cast<uint32_t>(obj.value(QStringLiteral("session_id")).toDouble(0));
        if (sid != stopSessionId) {
            return false;
        }
    }

    const QJsonValue resVal = obj.value(QStringLiteral("result"));
    if (resVal.isBool()) return resVal.toBool();
    if (resVal.isString()) return resVal.toString().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
    return false;
}

} // namespace

HdcMirrorSession::HdcMirrorSession(QObject* parent) : QObject(parent) {}

HdcMirrorSession::~HdcMirrorSession() {
    stop();
}

QSize HdcMirrorSession::videoSize() const {
    std::lock_guard<std::mutex> lock(m_sizeMutex);
    return m_videoSize;
}

QByteArray HdcMirrorSession::encodeRpcMessage(uint32_t sessionId, const QJsonObject& payload) {
    const QByteArray json = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    QByteArray frame;
    frame.reserve(28 + 4 + 4 + json.size() + 28);
    frame.append(kRpcHeader, 28);

    const uint32_t sidBE = qToBigEndian(sessionId);
    const uint32_t lenBE = qToBigEndian(static_cast<uint32_t>(json.size()));
    frame.append(reinterpret_cast<const char*>(&sidBE), 4);
    frame.append(reinterpret_cast<const char*>(&lenBE), 4);
    frame.append(json);
    frame.append(kRpcTail, 28);
    return frame;
}

QJsonObject HdcMirrorSession::buildHypiumApiRequest(const QString& api,
                                                    const QString& callerObj,
                                                    const QJsonArray& params) {
    QJsonObject paramsObj;
    paramsObj.insert(QStringLiteral("api"), api);
    paramsObj.insert(QStringLiteral("this"), callerObj);
    paramsObj.insert(QStringLiteral("args"), params);

    QJsonObject req;
    req.insert(QStringLiteral("module"), QString::fromLatin1(kHypiumModule));
    req.insert(QStringLiteral("method"), QStringLiteral("callHypiumApi"));
    req.insert(QStringLiteral("params"), paramsObj);
    return req;
}

QJsonObject HdcMirrorSession::buildCaptureRequest(const QString& api) {
    QJsonObject req;
    req.insert(QStringLiteral("module"), QString::fromLatin1(kHypiumModule));
    req.insert(QStringLiteral("method"), QStringLiteral("Captures"));
    QJsonObject params;
    params.insert(QStringLiteral("api"), api);
    req.insert(QStringLiteral("params"), params);
    return req;
}

QJsonObject HdcMirrorSession::buildGestureRequest(const QString& api, const QJsonObject& params) {
    QJsonObject p = params;
    p.insert(QStringLiteral("api"), api);
    QJsonObject req;
    req.insert(QStringLiteral("module"), QString::fromLatin1(kHypiumModule));
    req.insert(QStringLiteral("method"), QStringLiteral("Gestures"));
    req.insert(QStringLiteral("params"), p);
    return req;
}

bool HdcMirrorSession::extractLatestJpegFrame(QByteArray& buffer, QByteArray& outJpeg) {
    static const QByteArray soi("\xFF\xD8", 2);
    static const QByteArray eoi("\xFF\xD9", 2);

    qsizetype lastSoi = -1;
    qsizetype lastEoiEnd = -1;
    qsizetype searchFrom = 0;

    while (searchFrom < buffer.size()) {
        const qsizetype s = buffer.indexOf(soi, searchFrom);
        if (s < 0) break;
        const qsizetype e = buffer.indexOf(eoi, s + 2);
        if (e < 0) break;
        lastSoi = s;
        lastEoiEnd = e + 2;
        searchFrom = lastEoiEnd;
    }

    if (lastSoi >= 0 && lastEoiEnd > lastSoi) {
        outJpeg = buffer.mid(lastSoi, lastEoiEnd - lastSoi);
        buffer.remove(0, lastEoiEnd);
        return true;
    }

    // Discard noise if buffer exceeds 2MB with no valid SOI
    const qsizetype firstSoi = buffer.indexOf(soi);
    if (firstSoi > 0) {
        buffer.remove(0, firstSoi);
    } else if (firstSoi < 0 && buffer.size() > kMaxNoiseDiscardBytes) {
        // Preserve trailing single 0xFF byte in case SOI splits across recv calls
        if (static_cast<uint8_t>(buffer.back()) == 0xFF) {
            buffer = QByteArray("\xFF", 1);
        } else {
            buffer.clear();
        }
    }
    return false;
}

bool HdcMirrorSession::consumeStopCaptureChunk(StopDrainState& state,
                                               const QByteArray& chunk,
                                               uint32_t stopSessionId,
                                               uint32_t startSessionId,
                                               qsizetype maxDrainBytes) {
    if (state.gotStopTrue || state.fusedOverflow) {
        return state.gotStopTrue;
    }

    for (qsizetype i = 0; i < chunk.size(); ++i) {
        const uint8_t b = static_cast<uint8_t>(chunk.at(i));
        ++state.drainedBytes;
        if (state.drainedBytes > maxDrainBytes) {
            state.fusedOverflow = true;
            return false;
        }

        if (state.inJpeg) {
            if (state.prevWasFF && b == 0xD9) {
                state.inJpeg = false;
                state.prevWasFF = false;
            } else {
                state.prevWasFF = (b == 0xFF);
            }
            continue;
        }

        // Not currently in JPEG: check for SOI (0xFF 0xD8) even across chunk boundaries
        if (state.prevWasFF) {
            state.prevWasFF = false;
            if (b == 0xD8) {
                state.inJpeg = true;
                state.jsonLineAccum.clear();
                continue;
            }
            // Previous 0xFF was not SOI; emit it to line accumulator if needed
            state.jsonLineAccum.append(static_cast<char>(0xFF));
        }

        if (b == 0xFF) {
            state.prevWasFF = true;
            continue;
        }

        if (b == '\n') {
            if (isJsonStopTrue(state.jsonLineAccum, stopSessionId, startSessionId)) {
                state.gotStopTrue = true;
                state.jsonLineAccum.clear();
                return true;
            }
            state.jsonLineAccum.clear();
        } else {
            if (state.jsonLineAccum.size() < 65536) {
                state.jsonLineAccum.append(static_cast<char>(b));
            }
        }
    }

    return state.gotStopTrue;
}

void HdcMirrorSession::start(const QString& target) {
    stop();
    if (target.isEmpty() || m_hdcPath.isEmpty()) {
        emit sessionError(QStringLiteral("启动鸿蒙投屏失败：缺少设备标识或 hdc 路径"));
        return;
    }
    m_stopRequested.store(false);
    m_running.store(true);
    m_streamingMode.store(false);
    m_controlReady.store(false);
    m_frameBuffer.clear();

    m_workerThread = std::thread(&HdcMirrorSession::workerLoop, this, target, m_hdcPath);
}

void HdcMirrorSession::stop() {
    m_stopRequested.store(true);
    m_ctrlCv.notify_all();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    m_running.store(false);
    m_streamingMode.store(false);
    m_controlReady.store(false);
}

bool HdcMirrorSession::enqueueControl(const ControlAction& action) {
    if (!m_controlReady.load()) return false;
    {
        std::lock_guard<std::mutex> lock(m_ctrlMutex);
        // Coalesce consecutive TouchMove in place at back of queue to avoid 120Hz backlog
        if (action.kind == ControlAction::Kind::TouchMove && !m_ctrlQueue.empty() &&
            m_ctrlQueue.back().kind == ControlAction::Kind::TouchMove) {
            m_ctrlQueue.back() = action;
        } else {
            while (m_ctrlQueue.size() >= kMaxControlQueueSize) {
                // Drop oldest non-boundary move first if possible
                bool dropped = false;
                for (auto it = m_ctrlQueue.begin(); it != m_ctrlQueue.end(); ++it) {
                    if (it->kind == ControlAction::Kind::TouchMove) {
                        m_ctrlQueue.erase(it);
                        dropped = true;
                        break;
                    }
                }
                if (!dropped) m_ctrlQueue.pop_front();
            }
            m_ctrlQueue.push_back(action);
        }
    }
    m_ctrlCv.notify_one();
    return true;
}

bool HdcMirrorSession::enqueueTouchDown(int x, int y) {
    return enqueueControl({ControlAction::Kind::TouchDown, x, y, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueueTouchMove(int x, int y) {
    return enqueueControl({ControlAction::Kind::TouchMove, x, y, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueueTouchUp(int x, int y) {
    return enqueueControl({ControlAction::Kind::TouchUp, x, y, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueueClick(int x, int y) {
    return enqueueControl({ControlAction::Kind::Click, x, y, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueueSwipe(int x1, int y1, int x2, int y2, int speed) {
    return enqueueControl({ControlAction::Kind::Swipe, x1, y1, x2, y2, 0, speed});
}

bool HdcMirrorSession::enqueuePressBack() {
    return enqueueControl({ControlAction::Kind::KeyBack, 0, 0, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueuePressHome() {
    return enqueueControl({ControlAction::Kind::KeyHome, 0, 0, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueuePressRecent() {
    return enqueueControl({ControlAction::Kind::KeyRecent, 0, 0, 0, 0, 0, 0});
}

bool HdcMirrorSession::enqueueTriggerKey(int keyCode) {
    return enqueueControl({ControlAction::Kind::TriggerKey, 0, 0, 0, 0, keyCode, 0});
}

bool HdcMirrorSession::commitJpegToFrameBuffer(const QByteArray& jpegBytes) {
    QImage decoded;
    if (!decoded.loadFromData(jpegBytes, "JPEG")) {
        return false;
    }
    QImage rgb = decoded.format() == QImage::Format_RGB32
                     ? decoded
                     : decoded.convertToFormat(QImage::Format_RGB32);
    if (rgb.isNull()) return false;

    QImage& dst = m_frameBuffer.acquireWriteBuffer(rgb.width(), rgb.height());
    for (int y = 0; y < rgb.height(); ++y) {
        std::memcpy(dst.scanLine(y), rgb.constScanLine(y), static_cast<size_t>(rgb.width()) * 4);
    }
    m_frameBuffer.commitWriteBuffer();

    bool sizeChanged = false;
    {
        std::lock_guard<std::mutex> lock(m_sizeMutex);
        if (m_videoSize != rgb.size()) {
            m_videoSize = rgb.size();
            sizeChanged = true;
        }
    }
    if (sizeChanged) {
        emit videoSizeChanged(rgb.size());
    }
    emit frameReady();
    return true;
}

void HdcMirrorSession::controlWorkerLoop(uint16_t localPort, std::shared_ptr<std::atomic_bool> ctrlStop) {
    const int fd = connectTcpLocal(localPort);
    if (fd < 0) return;

    auto sendHypium = [&](const QJsonObject& req, QJsonObject& resp, int timeoutMs = 1500) -> bool {
        const uint32_t sid = m_nextSessionId.fetch_add(1);
        if (!sendAllTcp(fd, encodeRpcMessage(sid, req))) return false;
        return readJsonLineTcp(fd, timeoutMs, resp);
    };

    QJsonObject resp;
    if (!sendHypium(buildHypiumApiRequest(QStringLiteral("Driver.create"), QString()), resp) ||
        !resp.value(QStringLiteral("result")).toString().startsWith(QStringLiteral("Driver#"))) {
        ::close(fd);
        return;
    }
    const QString driverRef = resp.value(QStringLiteral("result")).toString();

    // Query display size & density
    QSize dispSize;
    int dispDpi = 0;
    if (sendHypium(buildHypiumApiRequest(QStringLiteral("Driver.getDisplaySize"), driverRef), resp)) {
        const QJsonObject szObj = resp.value(QStringLiteral("result")).toObject();
        const int w = szObj.value(QStringLiteral("x")).toInt(0);
        const int h = szObj.value(QStringLiteral("y")).toInt(0);
        if (w > 0 && h > 0) dispSize = QSize(w, h);
    }
    if (sendHypium(buildHypiumApiRequest(QStringLiteral("Driver.getDisplayDensity"), driverRef), resp)) {
        const QJsonValue dv = resp.value(QStringLiteral("result"));
        double density = dv.toDouble(0.0);
        if (dv.isObject()) {
            density = dv.toObject().value(QStringLiteral("x")).toDouble(0.0);
        }
        if (density > 0.5 && density <= 6.0) {
            dispDpi = static_cast<int>(std::lround(density * 160.0));
        } else if (density >= 120.0 && density <= 1200.0) {
            dispDpi = static_cast<int>(std::lround(density));
        }
    }
    if (!dispSize.isEmpty() || dispDpi > 0) {
        emit displayMetricsDetected(dispSize, dispDpi);
    }

    m_controlReady.store(true);

    while (!m_stopRequested.load() && !ctrlStop->load()) {
        ControlAction action;
        {
            std::unique_lock<std::mutex> lock(m_ctrlMutex);
            m_ctrlCv.wait_for(lock, std::chrono::milliseconds(100), [&]() {
                return !m_ctrlQueue.empty() || m_stopRequested.load() || ctrlStop->load();
            });
            if (m_stopRequested.load() || ctrlStop->load()) break;
            if (m_ctrlQueue.empty()) continue;
            action = m_ctrlQueue.front();
            m_ctrlQueue.pop_front();
        }

        QJsonObject req;
        switch (action.kind) {
        case ControlAction::Kind::TouchDown: {
            QJsonObject p; p.insert(QStringLiteral("x"), action.x); p.insert(QStringLiteral("y"), action.y);
            req = buildGestureRequest(QStringLiteral("touchDown"), p);
            break;
        }
        case ControlAction::Kind::TouchMove: {
            QJsonObject p; p.insert(QStringLiteral("x"), action.x); p.insert(QStringLiteral("y"), action.y);
            req = buildGestureRequest(QStringLiteral("touchMove"), p);
            break;
        }
        case ControlAction::Kind::TouchUp: {
            QJsonObject p; p.insert(QStringLiteral("x"), action.x); p.insert(QStringLiteral("y"), action.y);
            req = buildGestureRequest(QStringLiteral("touchUp"), p);
            break;
        }
        case ControlAction::Kind::KeyBack:
            req = buildGestureRequest(QStringLiteral("pressBack"));
            break;
        case ControlAction::Kind::KeyHome:
            req = buildGestureRequest(QStringLiteral("pressHome"));
            break;
        case ControlAction::Kind::KeyRecent:
            req = buildGestureRequest(QStringLiteral("pressRecentApp"));
            break;
        case ControlAction::Kind::Click:
            req = buildHypiumApiRequest(QStringLiteral("Driver.click"), driverRef, {action.x, action.y});
            break;
        case ControlAction::Kind::Swipe:
            req = buildHypiumApiRequest(QStringLiteral("Driver.swipe"), driverRef,
                                        {action.x, action.y, action.x2, action.y2, action.speed});
            break;
        case ControlAction::Kind::TriggerKey:
            req = buildHypiumApiRequest(QStringLiteral("Driver.triggerKey"), driverRef, {action.keyCode});
            break;
        }

        QJsonObject dummyResp;
        if (!sendHypium(req, dummyResp, 1500)) {
            break;
        }
    }

    m_controlReady.store(false);
    ::close(fd);
}

bool HdcMirrorSession::runSnapshotFallback(const QString& target, const QString& hdcPath,
                                           std::chrono::steady_clock::time_point& nextRetry8012) {
    int consecutiveFailures = 0;
    const QString remotePath = QStringLiteral("/data/local/tmp/dl_hm_frame.jpeg");
    const QString localPath = QDir::tempPath() + QStringLiteral("/dl_hm_frame_%1.jpeg")
                                                     .arg(QRandomGenerator::global()->generate());
    bool announcedStart = false;

    while (!m_stopRequested.load()) {
        if (std::chrono::steady_clock::now() >= nextRetry8012) {
            QFile::remove(localPath);
            return true; // Retry 8012 stream
        }

        const QString capCmd = QStringLiteral(
            "snapshot_display -f %1 -w 540 -h 1170 2>/dev/null || uitest screenCap -p %1 2>/dev/null")
                                   .arg(remotePath);
        const bool capOk = runBlockingHdc(hdcPath, {QStringLiteral("-t"), target, QStringLiteral("shell"), capCmd}, 4000);
        bool frameOk = false;
        if (capOk && runBlockingHdc(hdcPath, {QStringLiteral("-t"), target, QStringLiteral("file"),
                                              QStringLiteral("recv"), remotePath, localPath}, 4000)) {
            QFile f(localPath);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = f.readAll();
                f.close();
                frameOk = commitJpegToFrameBuffer(bytes);
            }
        }
        QFile::remove(localPath);

        if (frameOk) {
            consecutiveFailures = 0;
            if (!announcedStart) {
                announcedStart = true;
                emit sessionStarted(videoSize(), false);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        } else {
            ++consecutiveFailures;
            if (consecutiveFailures >= 6) {
                emit sessionError(QStringLiteral("鸿蒙截图降级模式连续失败 6 次，已停止"));
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(600));
        }
    }
    return false;
}

void HdcMirrorSession::workerLoop(QString target, QString hdcPath) {
    bool everStreamedFrame = false;

    while (!m_stopRequested.load()) {
        const uint16_t localPort = allocateFreeLocalPort();
        const QString localSpec = QStringLiteral("tcp:%1").arg(localPort);
        const QString remoteSpec = QStringLiteral("tcp:8012");

        bool fportAdded = runBlockingHdc(hdcPath, {QStringLiteral("-t"), target, QStringLiteral("fport"),
                                                   localSpec, remoteSpec}, 4000);
        int vfd = -1;
        bool handshakeOk = false;

        if (fportAdded) {
            for (int attempt = 0; attempt < 2 && !m_stopRequested.load(); ++attempt) {
                vfd = connectTcpLocal(localPort);
                if (vfd >= 0) {
                    const uint32_t sid = m_nextSessionId.fetch_add(1);
                    QJsonObject resp;
                    if (sendAllTcp(vfd, encodeRpcMessage(sid, buildHypiumApiRequest(QStringLiteral("Driver.create"), QString()))) &&
                        readJsonLineTcp(vfd, 1500, resp) &&
                        resp.value(QStringLiteral("result")).toString().startsWith(QStringLiteral("Driver#"))) {
                        handshakeOk = true;
                        break;
                    }
                    ::close(vfd);
                    vfd = -1;
                }
                if (attempt == 0) {
                    runBlockingHdc(hdcPath, {QStringLiteral("-t"), target, QStringLiteral("shell"),
                                             QStringLiteral("uitest start-daemon singleness >/dev/null 2>&1 &")}, 3000);
                    std::this_thread::sleep_for(std::chrono::milliseconds(400));
                }
            }
        }

        if (handshakeOk && vfd >= 0) {
            const uint32_t startSid = m_nextSessionId.fetch_add(1);
            QByteArray streamBuf;
            QJsonObject startResp;
            bool captureStarted = false;
            if (sendAllTcp(vfd, encodeRpcMessage(startSid, buildCaptureRequest(QStringLiteral("startCaptureScreen")))) &&
                readJsonLineTcp(vfd, 2200, startResp, &streamBuf) &&
                startResp.value(QStringLiteral("result")).toBool(false)) {
                captureStarted = true;
            }

            bool gotFirstFrame = false;
            auto ctrlStop = std::make_shared<std::atomic_bool>(false);
            std::thread ctrlThread;

            if (captureStarted) {
                const auto firstDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2200);
                char recvTmp[65536];

                while (!m_stopRequested.load()) {
                    QByteArray jpeg;
                    if (extractLatestJpegFrame(streamBuf, jpeg)) {
                        if (commitJpegToFrameBuffer(jpeg)) {
                            if (!gotFirstFrame) {
                                gotFirstFrame = true;
                                everStreamedFrame = true;
                                m_streamingMode.store(true);
                                emit sessionStarted(videoSize(), true);
                                ctrlThread = std::thread(&HdcMirrorSession::controlWorkerLoop, this, localPort, ctrlStop);
                            }
                        }
                    }

                    if (!gotFirstFrame && std::chrono::steady_clock::now() >= firstDeadline) {
                        break;
                    }

                    struct pollfd pfd { vfd, POLLIN, 0 };
                    const int pr = ::poll(&pfd, 1, 80);
                    if (pr < 0) {
                        if (errno == EINTR) continue;
                        break;
                    }
                    if (pr == 0) continue;

                    const ssize_t n = ::recv(vfd, recvTmp, sizeof(recvTmp), 0);
                    if (n <= 0) break;
                    streamBuf.append(recvTmp, static_cast<qsizetype>(n));
                }

                // Teardown: stop control thread first, then send stopCaptureScreen and drain up to 1200ms
                ctrlStop->store(true);
                m_ctrlCv.notify_all();
                if (ctrlThread.joinable()) {
                    ctrlThread.join();
                }

                const uint32_t stopSid = m_nextSessionId.fetch_add(1);
                if (sendAllTcp(vfd, encodeRpcMessage(stopSid, buildCaptureRequest(QStringLiteral("stopCaptureScreen"))))) {
                    StopDrainState drainState;
                    const auto stopDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
                    consumeStopCaptureChunk(drainState, streamBuf, stopSid, startSid);
                    char drainTmp[16384];
                    while (!drainState.gotStopTrue && !drainState.fusedOverflow &&
                           std::chrono::steady_clock::now() < stopDeadline) {
                        struct pollfd pfd { vfd, POLLIN, 0 };
                        const int pr = ::poll(&pfd, 1, 80);
                        if (pr <= 0) continue;
                        const ssize_t n = ::recv(vfd, drainTmp, sizeof(drainTmp), 0);
                        if (n <= 0) break;
                        consumeStopCaptureChunk(drainState,
                                                QByteArray(drainTmp, static_cast<qsizetype>(n)),
                                                stopSid, startSid);
                    }
                }
            }

            m_streamingMode.store(false);
            ::close(vfd);
        }

        if (fportAdded) {
            runBlockingHdc(hdcPath, {QStringLiteral("-t"), target, QStringLiteral("fport"),
                                     QStringLiteral("rm"), localSpec, remoteSpec}, 2000);
        }

        if (m_stopRequested.load()) break;

        if (everStreamedFrame) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        // Snapshot fallback for 10 seconds before retrying 8012
        auto nextRetry = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        if (!runSnapshotFallback(target, hdcPath, nextRetry)) {
            break;
        }
    }

    m_running.store(false);
    m_streamingMode.store(false);
    m_controlReady.store(false);
    emit sessionStopped();
}

} // namespace dl
