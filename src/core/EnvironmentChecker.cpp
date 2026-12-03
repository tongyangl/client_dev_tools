#include "core/EnvironmentChecker.h"

#include "core/AppConfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QThread>

#include <algorithm>
#include <csignal>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
}

namespace dl {

namespace {

QString canonicalExecutable(const QString& candidate) {
    if (candidate.trimmed().isEmpty()) {
        return {};
    }
    QFileInfo fi(candidate.trimmed());
    if (fi.exists() && fi.isFile() && fi.isExecutable()) {
        const QString canon = fi.canonicalFilePath();
        return canon.isEmpty() ? fi.absoluteFilePath() : canon;
    }
    return {};
}

QString canonicalExistingFile(const QString& candidate) {
    if (candidate.trimmed().isEmpty()) {
        return {};
    }
    QFileInfo fi(candidate.trimmed());
    if (fi.exists() && fi.isFile()) {
        const QString canon = fi.canonicalFilePath();
        return canon.isEmpty() ? fi.absoluteFilePath() : canon;
    }
    return {};
}

QString runSimpleProcess(const QString& program, const QStringList& args, int timeoutMs,
                         int* exitCodeOut = nullptr, QString* stderrOut = nullptr) {
    QProcess proc;
    proc.start(program, args);
    if (!proc.waitForStarted(std::min(timeoutMs, 1500))) {
        if (exitCodeOut) {
            *exitCodeOut = -1;
        }
        if (stderrOut) {
            *stderrOut = proc.errorString();
        }
        return {};
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        if (exitCodeOut) {
            *exitCodeOut = -2;
        }
        if (stderrOut) {
            *stderrOut = QStringLiteral("Process timed out");
        }
        return {};
    }
    if (exitCodeOut) {
        *exitCodeOut = proc.exitCode();
    }
    if (stderrOut) {
        *stderrOut = QString::fromUtf8(proc.readAllStandardError());
    }
    return QString::fromUtf8(proc.readAllStandardOutput());
}

QStringList sortedSubdirsDesc(const QString& dirPath) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        return {};
    }
    QStringList entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(entries.begin(), entries.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) > 0;
    });
    return entries;
}

bool isPort5037Listening() {
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), 5037);
    if (sock.waitForConnected(120)) {
        sock.abort();
        return true;
    }
    return false;
}

} // namespace

QString EnvironmentChecker::findAdbPath(const QString& preferred) {
    const QString home = QDir::homePath();
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    if (!AppConfig::instance().adbPath().isEmpty()) {
        candidates << AppConfig::instance().adbPath();
    }
    const QString androidHome = qEnvironmentVariable("ANDROID_HOME");
    if (!androidHome.isEmpty()) {
        candidates << androidHome + QStringLiteral("/platform-tools/adb");
    }
    const QString androidSdkRoot = qEnvironmentVariable("ANDROID_SDK_ROOT");
    if (!androidSdkRoot.isEmpty()) {
        candidates << androidSdkRoot + QStringLiteral("/platform-tools/adb");
    }
    candidates << QStringLiteral("/opt/homebrew/bin/adb")
               << QStringLiteral("/usr/local/bin/adb")
               << home + QStringLiteral("/Library/Android/sdk/platform-tools/adb");

    const QString inPath = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (!inPath.isEmpty()) {
        candidates << inPath;
    }

    for (const QString& c : candidates) {
        const QString found = canonicalExecutable(c);
        if (!found.isEmpty()) {
            if (AppConfig::instance().adbPath().isEmpty()) {
                AppConfig::instance().setAdbPath(found);
            }
            return found;
        }
    }
    return {};
}

QString EnvironmentChecker::findHdcPath(const QString& preferred) {
    const QString home = QDir::homePath();
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    if (!AppConfig::instance().hdcPath().isEmpty()) {
        candidates << AppConfig::instance().hdcPath();
    }

    for (const char* envVar : {"OHOS_SDK_HOME", "HOS_SDK_HOME", "DEVECO_SDK_HOME"}) {
        const QString base = qEnvironmentVariable(envVar);
        if (!base.isEmpty()) {
            candidates << base + QStringLiteral("/toolchains/hdc")
                       << base + QStringLiteral("/default/openharmony/toolchains/hdc")
                       << base + QStringLiteral("/default/hms/toolchains/hdc");
        }
    }

    const QString inPath = QStandardPaths::findExecutable(QStringLiteral("hdc"));
    if (!inPath.isEmpty()) {
        candidates << inPath;
    }

    candidates << QStringLiteral("/Applications/DevEco-Studio.app/Contents/sdk/default/openharmony/toolchains/hdc")
               << QStringLiteral("/Applications/DevEco-Studio.app/Contents/sdk/default/hms/toolchains/hdc")
               << QStringLiteral("/Applications/DevEco-Studio.app/Contents/tools/ohpm/bin/hdc");

    const QString ohosSdkDir = home + QStringLiteral("/Library/OpenHarmony/Sdk");
    for (const QString& api : sortedSubdirsDesc(ohosSdkDir)) {
        candidates << ohosSdkDir + QLatin1Char('/') + api + QStringLiteral("/toolchains/hdc");
    }

    const QString huaweiSdkDir = home + QStringLiteral("/Library/Huawei/Sdk/hmscore");
    for (const QString& ver : sortedSubdirsDesc(huaweiSdkDir)) {
        candidates << huaweiSdkDir + QLatin1Char('/') + ver + QStringLiteral("/toolchains/hdc");
    }

    candidates << QStringLiteral("/opt/homebrew/bin/hdc")
               << QStringLiteral("/usr/local/bin/hdc");

    for (const QString& c : candidates) {
        const QString found = canonicalExecutable(c);
        if (!found.isEmpty()) {
            if (AppConfig::instance().hdcPath().isEmpty()) {
                AppConfig::instance().setHdcPath(found);
            }
            return found;
        }
    }
    return {};
}

QString EnvironmentChecker::findIosDevicectlPath(const QString& preferred) {
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    if (!AppConfig::instance().iosDevicectlPath().isEmpty()) {
        candidates << AppConfig::instance().iosDevicectlPath();
    }

    const QString devDir = qEnvironmentVariable("DEVELOPER_DIR");
    if (!devDir.isEmpty()) {
        candidates << devDir + QStringLiteral("/usr/bin/devicectl");
    }

    int code = -1;
    const QString xcrunOut = runSimpleProcess(QStringLiteral("/usr/bin/xcrun"),
                                              {QStringLiteral("--find"), QStringLiteral("devicectl")},
                                              1500, &code)
                                 .trimmed();
    if (code == 0 && !xcrunOut.isEmpty()) {
        candidates << xcrunOut;
    }

    QDir apps(QStringLiteral("/Applications"));
    QStringList xcodes = apps.entryList({QStringLiteral("Xcode*.app")}, QDir::Dirs);
    std::sort(xcodes.begin(), xcodes.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) > 0;
    });
    for (const QString& x : xcodes) {
        candidates << QStringLiteral("/Applications/") + x +
                          QStringLiteral("/Contents/Developer/usr/bin/devicectl");
    }

    for (const QString& c : candidates) {
        const QString found = canonicalExecutable(c);
        if (!found.isEmpty()) {
            if (AppConfig::instance().iosDevicectlPath().isEmpty()) {
                AppConfig::instance().setIosDevicectlPath(found);
            }
            return found;
        }
    }
    return {};
}

QString EnvironmentChecker::findIosSimctlPath(const QString& preferred) {
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }

    const QString devDir = qEnvironmentVariable("DEVELOPER_DIR");
    if (!devDir.isEmpty()) {
        candidates << devDir + QStringLiteral("/usr/bin/simctl");
    }

    int code = -1;
    const QString xcrunOut = runSimpleProcess(QStringLiteral("/usr/bin/xcrun"),
                                              {QStringLiteral("--find"), QStringLiteral("simctl")},
                                              1500, &code)
                                 .trimmed();
    if (code == 0 && !xcrunOut.isEmpty()) {
        candidates << xcrunOut;
    }

    QDir apps(QStringLiteral("/Applications"));
    QStringList xcodes = apps.entryList({QStringLiteral("Xcode*.app")}, QDir::Dirs);
    std::sort(xcodes.begin(), xcodes.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) > 0;
    });
    for (const QString& x : xcodes) {
        candidates << QStringLiteral("/Applications/") + x +
                          QStringLiteral("/Contents/Developer/usr/bin/simctl");
    }

    for (const QString& c : candidates) {
        const QString found = canonicalExecutable(c);
        if (!found.isEmpty()) {
            return found;
        }
    }
    return {};
}

QString EnvironmentChecker::findIosSyslogPath(const QString& preferred) {
    const QString home = QDir::homePath();
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    candidates << QStringLiteral("/opt/homebrew/bin/idevicesyslog")
               << QStringLiteral("/usr/local/bin/idevicesyslog");
    const QString ideviceInPath = QStandardPaths::findExecutable(QStringLiteral("idevicesyslog"));
    if (!ideviceInPath.isEmpty()) {
        candidates << ideviceInPath;
    }

    candidates << QStringLiteral("/opt/homebrew/bin/pymobiledevice3")
               << QStringLiteral("/usr/local/bin/pymobiledevice3")
               << home + QStringLiteral("/.local/bin/pymobiledevice3");
    const QString pymobileInPath = QStandardPaths::findExecutable(QStringLiteral("pymobiledevice3"));
    if (!pymobileInPath.isEmpty()) {
        candidates << pymobileInPath;
    }

    for (const QString& c : candidates) {
        const QString found = canonicalExecutable(c);
        if (!found.isEmpty()) {
            return found;
        }
    }
    return {};
}

QString EnvironmentChecker::findScrcpyServerPath(const QString& preferred) {
    QStringList candidates;
    if (!preferred.isEmpty()) {
        candidates << preferred;
    }
    if (!AppConfig::instance().scrcpyServerPath().isEmpty()) {
        candidates << AppConfig::instance().scrcpyServerPath();
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates << appDir + QStringLiteral("/../Resources/scrcpy-server")
                   << appDir + QStringLiteral("/scrcpy-server");
    }

    candidates << QStringLiteral("/opt/homebrew/share/scrcpy/scrcpy-server")
               << QStringLiteral("/usr/local/share/scrcpy/scrcpy-server");

    const QString scrcpyBin = QStandardPaths::findExecutable(QStringLiteral("scrcpy"));
    if (!scrcpyBin.isEmpty()) {
        const QString binDir = QFileInfo(scrcpyBin).canonicalPath();
        candidates << binDir + QStringLiteral("/../share/scrcpy/scrcpy-server")
                   << binDir + QStringLiteral("/scrcpy-server");
    }

    for (const QString& c : candidates) {
        const QString found = canonicalExistingFile(c);
        if (!found.isEmpty()) {
            if (AppConfig::instance().scrcpyServerPath().isEmpty()) {
                AppConfig::instance().setScrcpyServerPath(found);
            }
            return found;
        }
    }
    return {};
}

bool EnvironmentChecker::isUsbmuxdAvailable() {
    return QFileInfo::exists(QStringLiteral("/var/run/usbmuxd"));
}

QString EnvironmentChecker::detectScrcpyServerVersion(const QString& serverPath) {
    if (!serverPath.isEmpty() && QFileInfo::exists(serverPath)) {
        QProcess unzip;
        unzip.start(QStringLiteral("/usr/bin/unzip"),
                    {QStringLiteral("-p"), serverPath, QStringLiteral("classes.dex")});
        if (unzip.waitForStarted(800) && unzip.waitForFinished(2500) && unzip.exitCode() == 0) {
            const QByteArray dex = unzip.readAllStandardOutput();
            static const QByteArray marker("The server version (");
            const qsizetype pos = dex.indexOf(marker);
            if (pos >= 0) {
                const qsizetype start = pos + marker.size();
                const qsizetype end = dex.indexOf(')', start);
                if (end > start && (end - start) <= 32) {
                    const QString ver = QString::fromLatin1(dex.mid(start, end - start)).trimmed();
                    if (!ver.isEmpty()) {
                        return ver;
                    }
                }
            }
        } else {
            unzip.kill();
            unzip.waitForFinished(300);
        }
    }

    const QString scrcpyBin = QStandardPaths::findExecutable(QStringLiteral("scrcpy"));
    if (!scrcpyBin.isEmpty()) {
        int code = -1;
        const QString out = runSimpleProcess(scrcpyBin, {QStringLiteral("--version")}, 1500, &code);
        if (code == 0) {
            static const QRegularExpression re(QStringLiteral(R"(scrcpy\s+([0-9]+(?:\.[0-9]+)*))"));
            const auto match = re.match(out);
            if (match.hasMatch()) {
                return match.captured(1);
            }
        }
    }

    return QStringLiteral("4.0");
}

int EnvironmentChecker::parseScrcpyMajorVersion(const QString& versionStr) {
    const QString trimmed = versionStr.trimmed();
    const qsizetype dot = trimmed.indexOf(QLatin1Char('.'));
    const QString majorPart = dot > 0 ? trimmed.left(dot) : trimmed;
    bool ok = false;
    const int major = majorPart.toInt(&ok);
    return ok && major > 0 ? major : 4;
}

bool EnvironmentChecker::isAdbDaemonReachable(int timeoutMs) {
    QTcpSocket sock;
    sock.connectToHost(QStringLiteral("127.0.0.1"), 5037);
    if (!sock.waitForConnected(timeoutMs)) {
        return false;
    }
    static const QByteArray req("000chost:version");
    if (sock.write(req) != req.size() || !sock.waitForBytesWritten(timeoutMs)) {
        return false;
    }
    QByteArray resp;
    while (resp.size() < 4 && sock.waitForReadyRead(timeoutMs)) {
        resp.append(sock.read(4 - resp.size()));
    }
    sock.disconnectFromHost();
    return resp.startsWith("OKAY");
}

bool EnvironmentChecker::isAdbDaemonError(const QString& stderrText) {
    const QString lower = stderrText.toLower();
    if (lower.contains(QStringLiteral("adb server didn't ack")) ||
        lower.contains(QStringLiteral("failed to start daemon")) ||
        lower.contains(QStringLiteral("cannot connect to daemon")) ||
        lower.contains(QStringLiteral("smartsocket")) ||
        lower.contains(QStringLiteral("protocol fault"))) {
        return true;
    }
    if (lower.contains(QStringLiteral("address already in use")) &&
        (lower.contains(QStringLiteral("5037")) || lower.contains(QStringLiteral("adb")))) {
        return true;
    }
    return false;
}

QString EnvironmentChecker::summarizeAdbError(const QString& stderrText) {
    const QString trimmed = stderrText.trimmed();
    if (trimmed.isEmpty()) {
        return QStringLiteral("ADB 执行失败（无错误输出）");
    }
    if (isAdbDaemonError(trimmed)) {
        return QStringLiteral("ADB 服务（127.0.0.1:5037）异常或假活，请重启 ADB 服务");
    }
    const QStringList lines = trimmed.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(QStringLiteral("* daemon"))) {
            continue;
        }
        return t.size() > 180 ? t.left(180) + QStringLiteral("...") : t;
    }
    const QString first = lines.isEmpty() ? trimmed : lines.first().trimmed();
    return first.size() > 180 ? first.left(180) + QStringLiteral("...") : first;
}

bool EnvironmentChecker::restartAdbServer(const QString& adbPath, QString* errorOut) {
    const QString adb = adbPath.isEmpty() ? findAdbPath() : adbPath;
    if (adb.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("未找到 adb 可执行文件");
        }
        return false;
    }

    runSimpleProcess(adb, {QStringLiteral("kill-server")}, 2000);
    for (int i = 0; i < 4; ++i) {
        if (!isPort5037Listening()) {
            break;
        }
        QThread::msleep(100);
    }

    if (isPort5037Listening()) {
        int lsofCode = -1;
        const QString lsofOut = runSimpleProcess(
            QStringLiteral("/usr/sbin/lsof"),
            {QStringLiteral("-nP"), QStringLiteral("-F"), QStringLiteral("pc"),
             QStringLiteral("-iTCP:5037"), QStringLiteral("-sTCP:LISTEN")},
            2000, &lsofCode);

        bool killedAny = false;
        if (lsofCode == 0 && !lsofOut.isEmpty()) {
            pid_t currentPid = -1;
            const QStringList lines = lsofOut.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            for (const QString& line : lines) {
                if (line.startsWith(QLatin1Char('p'))) {
                    currentPid = static_cast<pid_t>(line.mid(1).toLongLong());
                } else if (line.startsWith(QLatin1Char('c')) && currentPid > 1) {
                    const QString cmd = line.mid(1).trimmed().toLower();
                    if (cmd == QStringLiteral("adb") || cmd.startsWith(QStringLiteral("adb"))) {
                        if (::kill(currentPid, SIGKILL) == 0) {
                            killedAny = true;
                        }
                    }
                    currentPid = -1;
                }
            }
        }

        if (!killedAny) {
            runSimpleProcess(QStringLiteral("/usr/bin/pkill"),
                             {QStringLiteral("-9"), QStringLiteral("-x"), QStringLiteral("adb")},
                             1500);
        }

        for (int i = 0; i < 10; ++i) {
            if (!isPort5037Listening()) {
                break;
            }
            QThread::msleep(100);
        }
    }

    int startCode = -1;
    QString startErr;
    runSimpleProcess(adb, {QStringLiteral("start-server")}, 6000, &startCode, &startErr);
    for (int i = 0; i < 5; ++i) {
        if (isAdbDaemonReachable(400)) {
            return true;
        }
        QThread::msleep(120);
    }

    if (errorOut) {
        *errorOut = startErr.trimmed().isEmpty()
                        ? QStringLiteral("ADB 重启后 127.0.0.1:5037 仍不可达")
                        : summarizeAdbError(startErr);
    }
    return false;
}

bool EnvironmentChecker::checkFfmpegVideoToolbox(QString* detailOut) {
    const AVCodec* h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    const AVHWDeviceType vt = av_hwdevice_find_type_by_name("videotoolbox");
    const bool ok = (h264 != nullptr) && (vt != AV_HWDEVICE_TYPE_NONE);
    if (detailOut) {
        if (ok) {
            *detailOut = QStringLiteral("H.264 解码器与 Apple VideoToolbox 硬解可用");
        } else if (h264 != nullptr) {
            *detailOut = QStringLiteral("H.264 软解可用，但未检测到 VideoToolbox 硬解");
        } else {
            *detailOut = QStringLiteral("未找到 FFmpeg H.264 解码器");
        }
    }
    return ok;
}

EnvironmentReport EnvironmentChecker::runCheck() {
    EnvironmentReport report;
    report.adbPath = findAdbPath();
    report.hdcPath = findHdcPath();
    report.iosDevicectlPath = findIosDevicectlPath();
    report.iosSimctlPath = findIosSimctlPath();
    report.iosSyslogPath = findIosSyslogPath();
    report.scrcpyServerPath = findScrcpyServerPath();
    report.scrcpyVersion = detectScrcpyServerVersion(report.scrcpyServerPath);
    report.usbmuxdAvailable = isUsbmuxdAvailable();
    report.adbDaemonReachable = !report.adbPath.isEmpty() && isAdbDaemonReachable(400);

    QString ffmpegDetail;
    report.ffmpegHwAvailable = checkFfmpegVideoToolbox(&ffmpegDetail);

    const bool hasAltPlatform = !report.hdcPath.isEmpty() || !report.iosDevicectlPath.isEmpty() ||
                                !report.iosSimctlPath.isEmpty() || report.usbmuxdAvailable;

    // 1. adb
    CheckItem adbItem;
    adbItem.id = QStringLiteral("adb");
    adbItem.title = QStringLiteral("Android ADB");
    adbItem.required = !hasAltPlatform;
    adbItem.path = report.adbPath;
    adbItem.installHint = QStringLiteral("brew install android-platform-tools");
    if (!report.adbPath.isEmpty()) {
        adbItem.status = CheckStatus::Ok;
        adbItem.detail = QStringLiteral("已找到 adb");
    } else {
        adbItem.status = adbItem.required ? CheckStatus::Missing : CheckStatus::Warning;
        adbItem.detail = QStringLiteral("未检测到 adb（Android 调试不可用）");
    }
    report.items.push_back(adbItem);

    // 2. adb_daemon
    CheckItem daemonItem;
    daemonItem.id = QStringLiteral("adb_daemon");
    daemonItem.title = QStringLiteral("ADB 守护进程 (5037)");
    daemonItem.required = false;
    daemonItem.installHint = QStringLiteral("adb start-server");
    if (report.adbPath.isEmpty()) {
        daemonItem.status = CheckStatus::Warning;
        daemonItem.detail = QStringLiteral("未安装 adb，跳过守护进程探测");
    } else if (report.adbDaemonReachable) {
        daemonItem.status = CheckStatus::Ok;
        daemonItem.detail = QStringLiteral("127.0.0.1:5037 响应正常");
    } else {
        daemonItem.status = CheckStatus::Warning;
        daemonItem.detail = QStringLiteral("127.0.0.1:5037 未运行或无响应（启动时将自动拉起）");
    }
    report.items.push_back(daemonItem);

    // 3. scrcpy_server
    CheckItem scrcpyItem;
    scrcpyItem.id = QStringLiteral("scrcpy_server");
    scrcpyItem.title = QStringLiteral("scrcpy-server");
    scrcpyItem.required = false;
    scrcpyItem.path = report.scrcpyServerPath;
    scrcpyItem.installHint = QStringLiteral("brew install scrcpy");
    if (!report.scrcpyServerPath.isEmpty()) {
        scrcpyItem.status = CheckStatus::Ok;
        scrcpyItem.detail = QStringLiteral("版本 %1").arg(report.scrcpyVersion);
    } else {
        scrcpyItem.status = CheckStatus::Warning;
        scrcpyItem.detail = QStringLiteral("未检测到 scrcpy-server（Android 实时投屏需要）");
    }
    report.items.push_back(scrcpyItem);

    // 4. hdc
    CheckItem hdcItem;
    hdcItem.id = QStringLiteral("hdc");
    hdcItem.title = QStringLiteral("HarmonyOS HDC");
    hdcItem.required = false;
    hdcItem.path = report.hdcPath;
    hdcItem.installHint = QStringLiteral("安装 DevEco Studio 并在设置中配置 hdc 路径");
    if (!report.hdcPath.isEmpty()) {
        hdcItem.status = CheckStatus::Ok;
        hdcItem.detail = QStringLiteral("已找到 hdc（支持 HarmonyOS NEXT）");
    } else {
        hdcItem.status = CheckStatus::Warning;
        hdcItem.detail = QStringLiteral("未检测到 hdc（可选，用于 HarmonyOS NEXT）");
    }
    report.items.push_back(hdcItem);

    // 5. ios_devicectl
    CheckItem iosItem;
    iosItem.id = QStringLiteral("ios_devicectl");
    iosItem.title = QStringLiteral("iOS devicectl / simctl / usbmuxd");
    iosItem.required = false;
    iosItem.path = !report.iosDevicectlPath.isEmpty() ? report.iosDevicectlPath : report.iosSimctlPath;
    iosItem.installHint = QStringLiteral("安装 Xcode 并执行 xcode-select --install");
    if (!report.iosDevicectlPath.isEmpty() || !report.iosSimctlPath.isEmpty()) {
        iosItem.status = CheckStatus::Ok;
        QStringList parts;
        if (!report.iosDevicectlPath.isEmpty()) parts << QStringLiteral("devicectl");
        if (!report.iosSimctlPath.isEmpty()) parts << QStringLiteral("simctl");
        if (report.usbmuxdAvailable) parts << QStringLiteral("usbmuxd");
        iosItem.detail = QStringLiteral("可用组件: ") + parts.join(QStringLiteral(", "));
    } else if (report.usbmuxdAvailable) {
        iosItem.status = CheckStatus::Warning;
        iosItem.detail = QStringLiteral("usbmuxd 可用，但未检测到 Xcode devicectl/simctl");
    } else {
        iosItem.status = CheckStatus::Warning;
        iosItem.detail = QStringLiteral("未检测到 iOS 调试工具（可选）");
    }
    report.items.push_back(iosItem);

    // 6. ffmpeg_hw
    CheckItem ffmpegItem;
    ffmpegItem.id = QStringLiteral("ffmpeg_hw");
    ffmpegItem.title = QStringLiteral("FFmpeg VideoToolbox 硬解");
    ffmpegItem.required = true;
    ffmpegItem.detail = ffmpegDetail;
    ffmpegItem.installHint = QStringLiteral("brew install ffmpeg");
    if (report.ffmpegHwAvailable) {
        ffmpegItem.status = CheckStatus::Ok;
    } else if (avcodec_find_decoder(AV_CODEC_ID_H264) != nullptr) {
        ffmpegItem.status = CheckStatus::Warning;
        ffmpegItem.required = false;
    } else {
        ffmpegItem.status = CheckStatus::Missing;
    }
    report.items.push_back(ffmpegItem);

    return report;
}

} // namespace dl
