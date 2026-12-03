#include "scrcpy/ScrcpySession.h"

#include "core/EnvironmentChecker.h"
#include "scrcpy/VideoDecoder.h"

#include <QProcess>
#include <QRandomGenerator>
#include <QtEndian>

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace dl {

namespace {

bool runBlockingAdb(const QString& adbPath, const QStringList& args, int timeoutMs,
                    QString* stderrOut = nullptr) {
    QProcess proc;
    proc.start(adbPath, args);
    if (!proc.waitForStarted(2000)) {
        if (stderrOut) *stderrOut = proc.errorString();
        return false;
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        if (stderrOut) *stderrOut = QStringLiteral("ADB 命令超时");
        return false;
    }
    if (stderrOut) *stderrOut = QString::fromUtf8(proc.readAllStandardError());
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

int connectLocalTcp(uint16_t port, int rcvTimeoutMs) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    if (rcvTimeoutMs > 0) {
        struct timeval tv {};
        tv.tv_sec = rcvTimeoutMs / 1000;
        tv.tv_usec = (rcvTimeoutMs % 1000) * 1000;
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }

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

bool readExact(int fd, uint8_t* dst, size_t len, const std::atomic_bool& stopFlag) {
    size_t got = 0;
    while (got < len && !stopFlag.load()) {
        const ssize_t n = ::recv(fd, dst + got, len - got, 0);
        if (n > 0) {
            got += static_cast<size_t>(n);
        } else if (n == 0) {
            return false;
        } else {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return false;
        }
    }
    return got == len;
}

bool writeAll(int fd, const uint8_t* src, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::send(fd, src + sent, len - sent, 0);
        if (n > 0) {
            sent += static_cast<size_t>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

} // namespace

ScrcpySession::ScrcpySession(QObject* parent) : QObject(parent) {}

ScrcpySession::~ScrcpySession() {
    stop();
}

void ScrcpySession::setTools(const QString& adbPath, const QString& serverPath, const QString& serverVersion) {
    m_adbPath = adbPath;
    m_serverPath = serverPath;
    m_serverVersion = serverVersion;
}

void ScrcpySession::setVideoConfig(int maxSize, int bitRate, int maxFps) {
    m_maxSize = maxSize;
    m_bitRate = bitRate;
    m_maxFps = maxFps;
}

QSize ScrcpySession::videoSize() const {
    std::lock_guard<std::mutex> lock(m_sizeMutex);
    return m_videoSize;
}

void ScrcpySession::start(const QString& serial) {
    stop();
    if (serial.isEmpty() || m_adbPath.isEmpty() || m_serverPath.isEmpty()) {
        emit sessionError(QStringLiteral("启动 scrcpy 失败：缺少设备序列号、adb 或 scrcpy-server"));
        return;
    }

    const QString version = m_serverVersion.isEmpty()
                                ? EnvironmentChecker::detectScrcpyServerVersion(m_serverPath)
                                : m_serverVersion;
    m_stopRequested.store(false);
    m_running.store(true);
    m_frameBuffer.clear();

    m_workerThread = std::thread(&ScrcpySession::workerLoop, this, serial, m_adbPath,
                                 m_serverPath, version, m_maxSize, m_bitRate, m_maxFps);
}

void ScrcpySession::stop() {
    m_stopRequested.store(true);
    closeSockets();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    m_running.store(false);
}

void ScrcpySession::closeSockets() {
    const int vfd = m_videoFd.exchange(-1);
    if (vfd >= 0) {
        ::shutdown(vfd, SHUT_RDWR);
        ::close(vfd);
    }
    const int cfd = m_controlFd.exchange(-1);
    if (cfd >= 0) {
        ::shutdown(cfd, SHUT_RDWR);
        ::close(cfd);
    }
}

bool ScrcpySession::sendControlPacket(const QByteArray& packet) {
    std::lock_guard<std::mutex> lock(m_controlWriteMutex);
    const int cfd = m_controlFd.load();
    if (cfd < 0 || packet.isEmpty()) {
        return false;
    }
    return writeAll(cfd, reinterpret_cast<const uint8_t*>(packet.constData()),
                    static_cast<size_t>(packet.size()));
}

bool ScrcpySession::sendTouchEvent(uint8_t action, int x, int y, uint16_t width, uint16_t height,
                                   uint64_t pointerId) {
    const uint16_t pressure = (action == static_cast<uint8_t>(AndroidMotionAction::Up) ||
                               action == static_cast<uint8_t>(AndroidMotionAction::Cancel))
                                  ? 0
                                  : 0xFFFF;
    const uint32_t buttons = (action == static_cast<uint8_t>(AndroidMotionAction::Up) ||
                              action == static_cast<uint8_t>(AndroidMotionAction::Cancel))
                                 ? 0
                                 : 1;
    return sendControlPacket(ScrcpyProtocol::encodeTouchEvent(action, pointerId, x, y,
                                                              width, height, pressure, 1, buttons));
}

bool ScrcpySession::sendKeyEvent(uint8_t action, int32_t keyCode, int32_t repeat, int32_t metaState) {
    return sendControlPacket(ScrcpyProtocol::encodeKeyEvent(action, keyCode, repeat, metaState));
}

bool ScrcpySession::sendInjectText(const QString& text) {
    return sendControlPacket(ScrcpyProtocol::encodeInjectText(text));
}

bool ScrcpySession::sendScrollEvent(int x, int y, uint16_t width, uint16_t height,
                                    double hScroll, double vScroll) {
    return sendControlPacket(ScrcpyProtocol::encodeScrollEvent(x, y, width, height, hScroll, vScroll));
}

bool ScrcpySession::sendBackOrScreenOn(uint8_t action) {
    return sendControlPacket(ScrcpyProtocol::encodeBackOrScreenOn(action));
}

bool ScrcpySession::requestClipboard(ScrcpyCopyKey copyKey) {
    return sendControlPacket(ScrcpyProtocol::encodeGetClipboard(copyKey));
}

uint64_t ScrcpySession::setDeviceClipboard(const QString& text, bool paste) {
    const uint64_t seq = m_clipSeq.fetch_add(1);
    if (!sendControlPacket(ScrcpyProtocol::encodeSetClipboard(seq, text, paste))) {
        return 0;
    }
    return seq;
}

void ScrcpySession::controlRecvLoop(int controlFd) {
    QByteArray buffer;
    uint8_t chunk[4096];
    while (!m_stopRequested.load() && m_controlFd.load() == controlFd) {
        const ssize_t n = ::recv(controlFd, chunk, sizeof(chunk), 0);
        if (n > 0) {
            buffer.append(reinterpret_cast<const char*>(chunk), static_cast<qsizetype>(n));
            QVector<ScrcpyDeviceMessage> messages;
            QString err;
            if (!ScrcpyProtocol::parseDeviceMessages(buffer, messages, &err)) {
                break;
            }
            for (const auto& msg : messages) {
                if (msg.type == ScrcpyDeviceMessage::Type::Clipboard) {
                    emit deviceClipboardChanged(msg.clipboardText);
                } else if (msg.type == ScrcpyDeviceMessage::Type::AckClipboard) {
                    emit clipboardAckReceived(msg.ackSequence);
                }
            }
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            break;
        }
    }
}

void ScrcpySession::workerLoop(QString serial, QString adbPath, QString serverPath, QString version,
                               int maxSize, int bitRate, int maxFps) {
    const uint32_t scid = QRandomGenerator::global()->bounded(0x10000000U, 0x7FFFFFFFU);
    const QString scidHex = QString::asprintf("%08x", scid);
    const int major = EnvironmentChecker::parseScrcpyMajorVersion(version);
    const uint16_t localPort = static_cast<uint16_t>(27183 + (scid % 1000));
    const QString forwardSpec = QStringLiteral("tcp:%1").arg(localPort);
    const QString abstractSock = QStringLiteral("localabstract:scrcpy_%1").arg(scidHex);

    QProcess serverProc;
    bool forwardAdded = false;
    std::thread controlThread;

    auto cleanup = [&]() {
        m_stopRequested.store(true);
        closeSockets();
        if (controlThread.joinable()) {
            controlThread.join();
        }
        if (serverProc.state() != QProcess::NotRunning) {
            serverProc.kill();
            serverProc.waitForFinished(1000);
        }
        if (forwardAdded) {
            runBlockingAdb(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("forward"),
                                     QStringLiteral("--remove"), forwardSpec}, 2000);
        }
        m_running.store(false);
        emit sessionStopped();
    };

    // 1. Push scrcpy-server.jar (with one daemon auto-heal retry)
    QString err;
    if (!runBlockingAdb(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("push"),
                                  serverPath, QStringLiteral("/data/local/tmp/scrcpy-server.jar")},
                        10000, &err)) {
        if (EnvironmentChecker::isAdbDaemonError(err)) {
            EnvironmentChecker::restartAdbServer(adbPath);
            runBlockingAdb(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("push"),
                                     serverPath, QStringLiteral("/data/local/tmp/scrcpy-server.jar")},
                           10000, &err);
        }
        if (!err.isEmpty() && !runBlockingAdb(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"),
                                                        QStringLiteral("test -s /data/local/tmp/scrcpy-server.jar")},
                                              3000)) {
            emit sessionError(QStringLiteral("推送 scrcpy-server 失败: ") + EnvironmentChecker::summarizeAdbError(err));
            cleanup();
            return;
        }
    }

    if (m_stopRequested.load()) {
        cleanup();
        return;
    }

    // 2. adb forward
    if (!runBlockingAdb(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("forward"),
                                  forwardSpec, abstractSock}, 5000, &err)) {
        emit sessionError(QStringLiteral("ADB 端口转发失败: ") + EnvironmentChecker::summarizeAdbError(err));
        cleanup();
        return;
    }
    forwardAdded = true;

    // 3. Start remote app_process
    const QString launchCmd = ScrcpyProtocol::buildServerLaunchCommand(
        version, scidHex, maxSize, bitRate, maxFps, true, true);
    serverProc.start(adbPath, {QStringLiteral("-s"), serial, QStringLiteral("shell"), launchCmd});
    if (!serverProc.waitForStarted(3000)) {
        emit sessionError(QStringLiteral("无法启动远端 scrcpy-server"));
        cleanup();
        return;
    }

    // 4. Connect Video socket and verify 1-byte dummy byte (up to 50 x 80ms)
    int vfd = -1;
    for (int attempt = 0; attempt < 50 && !m_stopRequested.load(); ++attempt) {
        const int fd = connectLocalTcp(localPort, 200);
        if (fd >= 0) {
            uint8_t dummy = 0;
            const ssize_t n = ::recv(fd, &dummy, 1, 0);
            if (n == 1) {
                vfd = fd;
                break;
            }
            ::close(fd);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
    if (vfd < 0) {
        const QString serverErr = QString::fromUtf8(serverProc.readAllStandardError()).trimmed();
        emit sessionError(serverErr.isEmpty()
                              ? QStringLiteral("连接 scrcpy 视频流超时（未收到 dummy byte）")
                              : QStringLiteral("scrcpy 服务端启动失败: ") + serverErr.left(240));
        cleanup();
        return;
    }

    // Configure 500ms receive timeout on video socket
    {
        struct timeval tv {};
        tv.tv_sec = 0;
        tv.tv_usec = 500 * 1000;
        ::setsockopt(vfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    }
    m_videoFd.store(vfd);

    // 5. Connect Control socket + start control receive thread
    const int cfd = connectLocalTcp(localPort, 500);
    if (cfd >= 0) {
        m_controlFd.store(cfd);
        controlThread = std::thread(&ScrcpySession::controlRecvLoop, this, cfd);
    }

    // 6. Read 64B deviceName
    uint8_t nameBuf[64]{};
    if (!readExact(vfd, nameBuf, sizeof(nameBuf), m_stopRequested)) {
        emit sessionError(QStringLiteral("读取 scrcpy 设备名称失败"));
        cleanup();
        return;
    }
    nameBuf[63] = '\0';
    const QString deviceName = QString::fromUtf8(reinterpret_cast<const char*>(nameBuf)).trimmed();

    // 7. Read codec header
    QSize currentSize;
    if (major >= 4) {
        uint8_t codecIdBuf[4]{};
        if (!readExact(vfd, codecIdBuf, 4, m_stopRequested)) {
            emit sessionError(QStringLiteral("读取 scrcpy 4.x codecId 失败"));
            cleanup();
            return;
        }
        uint8_t firstHdrBuf[12]{};
        if (!readExact(vfd, firstHdrBuf, 12, m_stopRequested)) {
            emit sessionError(QStringLiteral("读取 scrcpy 4.x 初始分辨率元包失败"));
            cleanup();
            return;
        }
        const ScrcpyPacketHeader meta = ScrcpyProtocol::parseVideoPacketHeader(firstHdrBuf, major);
        if (meta.isResolutionMeta && meta.metaWidth > 0 && meta.metaHeight > 0) {
            currentSize = QSize(static_cast<int>(meta.metaWidth), static_cast<int>(meta.metaHeight));
        }
    } else {
        uint8_t codecMetaBuf[12]{};
        if (!readExact(vfd, codecMetaBuf, 12, m_stopRequested)) {
            emit sessionError(QStringLiteral("读取 scrcpy codecMeta 失败"));
            cleanup();
            return;
        }
        const ScrcpyCodecMetaV3 meta = ScrcpyProtocol::parseCodecMetaV3(codecMetaBuf);
        currentSize = QSize(static_cast<int>(meta.width), static_cast<int>(meta.height));
    }

    {
        std::lock_guard<std::mutex> lock(m_sizeMutex);
        m_videoSize = currentSize;
    }

    // 8. Open VideoDecoder
    VideoDecoder decoder;
    QString decErr;
    if (!decoder.open(true, &decErr)) {
        emit sessionError(decErr);
        cleanup();
        return;
    }

    emit sessionStarted(deviceName, currentSize, decoder.isHardwareAccelerated());

    // 9. Main video read/decode loop
    std::vector<uint8_t> pktBuf;
    pktBuf.reserve(256 * 1024);

    while (!m_stopRequested.load()) {
        uint8_t hdrBuf[12]{};
        if (!readExact(vfd, hdrBuf, 12, m_stopRequested)) {
            break;
        }
        const ScrcpyPacketHeader hdr = ScrcpyProtocol::parseVideoPacketHeader(hdrBuf, major);
        if (hdr.isResolutionMeta) {
            const QSize newSize(static_cast<int>(hdr.metaWidth), static_cast<int>(hdr.metaHeight));
            if (!newSize.isEmpty() && newSize != currentSize) {
                currentSize = newSize;
                {
                    std::lock_guard<std::mutex> lock(m_sizeMutex);
                    m_videoSize = newSize;
                }
                emit videoSizeChanged(newSize);
            }
            continue;
        }
        if (hdr.size == 0 || hdr.size > ScrcpyProtocol::kMaxVideoPacketBytes) {
            break;
        }
        pktBuf.resize(hdr.size);
        if (!readExact(vfd, pktBuf.data(), hdr.size, m_stopRequested)) {
            break;
        }

        QSize decodedSize;
        if (decoder.decodePacket(pktBuf.data(), static_cast<int>(hdr.size), hdr.isConfig,
                                 m_frameBuffer, &decodedSize)) {
            if (!decodedSize.isEmpty() && decodedSize != currentSize) {
                currentSize = decodedSize;
                {
                    std::lock_guard<std::mutex> lock(m_sizeMutex);
                    m_videoSize = decodedSize;
                }
                emit videoSizeChanged(decodedSize);
            }
            emit frameReady();
        }
    }

    cleanup();
}

} // namespace dl
