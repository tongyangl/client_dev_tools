#include "adb/AdbManager.h"

#include "core/EnvironmentChecker.h"

#include <QFile>
#include <QPointer>
#include <QRegularExpression>

#include <thread>

namespace dl {

AdbManager::AdbManager(QObject* parent)
    : QObject(parent),
      m_client(new AdbClient(this)),
      m_runner(new AdbCommandRunner(this)) {
    connect(m_client, &AdbClient::rawDevicesUpdated, this, &AdbManager::onRawDevicesUpdated);
    connect(m_client, &AdbClient::connectionError, this, [this](const QString& err) {
        if (EnvironmentChecker::isAdbDaemonError(err)) {
            emit daemonErrorDetected(EnvironmentChecker::summarizeAdbError(err));
        }
    });
}

AdbManager::~AdbManager() {
    stop();
}

void AdbManager::setAdbPath(const QString& path) {
    m_runner->setAdbPath(path);
}

void AdbManager::start() {
    if (m_started) return;
    m_started = true;
    if (m_runner->adbPath().isEmpty()) {
        return;
    }

    if (!m_client->isConnected()) {
        m_runner->runAsync({QStringLiteral("start-server")}, 5000, [this](const AdbCommandResult& res) {
            if (!m_started) return;
            if (!res.success && EnvironmentChecker::isAdbDaemonError(res.stderrText() + res.errorString)) {
                emit logMessage(QStringLiteral("[ADB] 检测到 5037 异常，尝试自动重启 ADB 服务..."));
                restartAdbServerAsync([this](bool ok, const QString& detail) {
                    if (!m_started) return;
                    emit logMessage(ok ? QStringLiteral("[ADB] 自动重启成功")
                                       : QStringLiteral("[ADB] 自动重启失败: ") + detail);
                    m_client->startTracking();
                });
            } else {
                m_client->startTracking();
            }
        });
    } else {
        m_client->startTracking();
    }
}

void AdbManager::stop() {
    m_started = false;
    m_client->stopTracking();
}

QVector<DeviceInfo> AdbManager::devices() const {
    QVector<DeviceInfo> list;
    list.reserve(m_deviceOrder.size());
    for (const QString& serial : m_deviceOrder) {
        auto it = m_devices.constFind(serial);
        if (it != m_devices.constEnd()) {
            list.push_back(it.value());
        }
    }
    return list;
}

DeviceInfo AdbManager::deviceBySerial(const QString& serial) const {
    return m_devices.value(serial);
}

void AdbManager::restartAdbServerAsync(std::function<void(bool, const QString&)> callback) {
    if (m_restarting) {
        if (callback) callback(false, QStringLiteral("ADB 正在重启中"));
        return;
    }
    m_restarting = true;
    m_client->stopTracking();

    const QString adb = m_runner->adbPath();
    QPointer<AdbManager> guard(this);
    std::thread([guard, adb, cb = std::move(callback)]() mutable {
        QString err;
        const bool ok = EnvironmentChecker::restartAdbServer(adb, &err);
        if (!guard) return;
        QMetaObject::invokeMethod(
            guard.data(),
            [guard, ok, err, cb = std::move(cb)]() {
                if (!guard) return;
                guard->m_restarting = false;
                if (guard->m_started) {
                    guard->m_client->startTracking();
                }
                if (cb) {
                    cb(ok, ok ? QStringLiteral("ADB 服务重启成功") : err);
                }
            },
            Qt::QueuedConnection);
    }).detach();
}

void AdbManager::onRawDevicesUpdated(const QVector<QPair<QString, QString>>& rawList) {
    QHash<QString, DeviceInfo> next;
    QStringList order;
    QStringList needMeta;

    for (const auto& pair : rawList) {
        const QString& serial = pair.first;
        const QString& state = pair.second;
        order << serial;

        DeviceInfo info = m_devices.value(serial);
        const bool newlyOnline = (info.state != QStringLiteral("device") && state == QStringLiteral("device"));
        info.platform = DevicePlatform::Android;
        info.serial = serial;
        info.state = state;
        if (info.densityDpi <= 0) {
            info.densityDpi = 420;
        }
        next.insert(serial, info);

        if (state == QStringLiteral("device") &&
            (newlyOnline || info.model.isEmpty() || info.screenSize.isEmpty())) {
            needMeta << serial;
        }
    }

    m_devices = std::move(next);
    m_deviceOrder = std::move(order);
    emit devicesChanged(devices());

    for (const QString& serial : needMeta) {
        refreshDeviceMetadata(serial);
    }
}

void AdbManager::refreshDeviceMetadata(const QString& serial) {
    const QString cmd = QStringLiteral(
        "echo MODEL=$(getprop ro.product.model);"
        "echo VER=$(getprop ro.build.version.release);"
        "echo SIZE=$(wm size 2>/dev/null | tail -n 1);"
        "echo DENSITY=$(wm density 2>/dev/null | tail -n 1)");
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 6000,
                           [this, serial](const AdbCommandResult& res) {
                               if (!res.success || !m_devices.contains(serial)) return;
                               DeviceInfo& info = m_devices[serial];
                               const QStringList lines = res.stdoutText().split(QLatin1Char('\n'));
                               static const QRegularExpression sizeRe(QStringLiteral(R"((\d+)\s*x\s*(\d+))"));
                               static const QRegularExpression densRe(QStringLiteral(R"((\d+))"));

                               for (const QString& raw : lines) {
                                   const QString line = raw.trimmed();
                                   if (line.startsWith(QStringLiteral("MODEL="))) {
                                       info.model = line.mid(6).trimmed();
                                   } else if (line.startsWith(QStringLiteral("VER="))) {
                                       info.androidVersion = line.mid(4).trimmed();
                                   } else if (line.startsWith(QStringLiteral("SIZE="))) {
                                       const auto m = sizeRe.match(line.mid(5));
                                       if (m.hasMatch()) {
                                           info.screenSize = QSize(m.captured(1).toInt(), m.captured(2).toInt());
                                       }
                                   } else if (line.startsWith(QStringLiteral("DENSITY="))) {
                                       const auto m = densRe.match(line.mid(8));
                                       if (m.hasMatch()) {
                                           const int dpi = m.captured(1).toInt();
                                           if (dpi >= 120 && dpi <= 1200) {
                                               info.densityDpi = dpi;
                                           }
                                       }
                                   }
                               }
                               emit devicesChanged(devices());
                           });
}

void AdbManager::queryForegroundActivity(
    const QString& serial,
    std::function<void(const QString&, const QString&)> callback) {
    const QString cmd = QStringLiteral(
        "dumpsys activity activities | grep -E 'mResumedActivity|topResumedActivity' | head -n 1");
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 4000,
                           [this, serial, cb = std::move(callback)](const AdbCommandResult& res) {
                               QString pkg, act;
                               if (res.success) {
                                   static const QRegularExpression re(
                                       QStringLiteral(R"(([a-zA-Z0-9_.-]+)/([a-zA-Z0-9_.$]+))"));
                                   const auto m = re.match(res.stdoutText());
                                   if (m.hasMatch()) {
                                       pkg = m.captured(1);
                                       act = m.captured(2);
                                       if (act.startsWith(QLatin1Char('.'))) {
                                           act = pkg + act;
                                       }
                                   }
                               }
                               if (!pkg.isEmpty() && m_devices.contains(serial)) {
                                   DeviceInfo& info = m_devices[serial];
                                   if (info.currentPackage != pkg || info.currentActivity != act) {
                                       info.currentPackage = pkg;
                                       info.currentActivity = act;
                                       emit devicesChanged(devices());
                                   }
                               }
                               if (cb) cb(pkg, act);
                           });
}

void AdbManager::queryPid(const QString& serial, const QString& packageName,
                          std::function<void(const QString&)> callback) {
    if (packageName.trimmed().isEmpty()) {
        if (callback) callback({});
        return;
    }
    m_runner->runForDevice(serial, {QStringLiteral("shell"), QStringLiteral("pidof"), QStringLiteral("-s"), packageName},
                           3000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               const QString pid = res.success ? res.stdoutText().trimmed() : QString();
                               if (cb) cb(pid);
                           });
}

void AdbManager::installApk(const QString& serial, const QString& apkPath,
                            std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial,
                           {QStringLiteral("install"), QStringLiteral("-r"), QStringLiteral("-d"),
                            QStringLiteral("-t"), apkPath},
                           90000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               const QString out = (res.stdoutText() + QLatin1Char('\n') + res.stderrText()).trimmed();
                               const bool ok = res.success && !out.contains(QStringLiteral("Failure"));
                               if (cb) cb(ok, out.isEmpty() ? res.errorString : out);
                           });
}

void AdbManager::clearAppData(const QString& serial, const QString& packageName,
                              std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial, {QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("clear"), packageName},
                           8000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               if (cb) cb(res.success && out.contains(QStringLiteral("Success")),
                                          out.isEmpty() ? res.errorString : out);
                           });
}

void AdbManager::forceStopApp(const QString& serial, const QString& packageName,
                              std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial,
                           {QStringLiteral("shell"), QStringLiteral("am"), QStringLiteral("force-stop"), packageName},
                           5000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已强杀进程") : res.errorString);
                           });
}

void AdbManager::captureScreenshot(const QString& serial, const QString& savePath,
                                   std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial, {QStringLiteral("exec-out"), QStringLiteral("screencap"), QStringLiteral("-p")},
                           10000, [savePath, cb = std::move(callback)](const AdbCommandResult& res) {
                               if (!res.success || res.stdoutData.size() < 8) {
                                   if (cb) cb(false, res.errorString.isEmpty() ? QStringLiteral("截屏输出为空") : res.errorString);
                                   return;
                               }
                               QFile file(savePath);
                               if (!file.open(QIODevice::WriteOnly)) {
                                   if (cb) cb(false, QStringLiteral("无法写入截图文件: ") + file.errorString());
                                   return;
                               }
                               file.write(res.stdoutData);
                               file.close();
                               if (cb) cb(true, savePath);
                           });
}

void AdbManager::setLayoutBounds(const QString& serial, bool enabled,
                                 std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("setprop debug.layout %1 && service call activity 1599295570 >/dev/null 2>&1")
                            .arg(enabled ? QStringLiteral("true") : QStringLiteral("false"));
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 5000,
                           [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已更新布局边界") : res.errorString);
                           });
}

void AdbManager::setGpuOverdraw(const QString& serial, bool enabled,
                                std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("setprop debug.hwui.overdraw %1 && service call activity 1599295570 >/dev/null 2>&1")
                            .arg(enabled ? QStringLiteral("show") : QStringLiteral("false"));
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 5000,
                           [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已更新 GPU 过绘") : res.errorString);
                           });
}

void AdbManager::setAnimationScale(const QString& serial, double scale,
                                   std::function<void(bool, const QString&)> callback) {
    const QString val = QString::number(scale, 'f', 2);
    const QString cmd = QStringLiteral(
                            "settings put global window_animation_scale %1 && "
                            "settings put global transition_animation_scale %1 && "
                            "settings put global animator_duration_scale %1")
                            .arg(val);
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 5000,
                           [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已更新动画倍速") : res.errorString);
                           });
}

void AdbManager::openDeepLink(const QString& serial, const QString& uri,
                              std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("am start -a android.intent.action.VIEW -d %1").arg(shellQuote(uri));
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 6000,
                           [cb = std::move(callback)](const AdbCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               const bool ok = res.success && !out.contains(QStringLiteral("Error:"));
                               if (cb) cb(ok, out.isEmpty() ? res.errorString : out);
                           });
}

void AdbManager::startActivity(const QString& serial, const QString& component,
                               std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("am start -n %1").arg(shellQuote(component));
    m_runner->runForDevice(serial, {QStringLiteral("shell"), cmd}, 6000,
                           [cb = std::move(callback)](const AdbCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               const bool ok = res.success && !out.contains(QStringLiteral("Error:"));
                               if (cb) cb(ok, out.isEmpty() ? res.errorString : out);
                           });
}

void AdbManager::sendKeyEvent(const QString& serial, int keyCode,
                              std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial,
                           {QStringLiteral("shell"), QStringLiteral("input"), QStringLiteral("keyevent"),
                            QString::number(keyCode)},
                           4000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.errorString);
                           });
}

void AdbManager::sendTap(const QString& serial, int x, int y,
                         std::function<void(bool, const QString&)> callback) {
    m_runner->runForDevice(serial,
                           {QStringLiteral("shell"), QStringLiteral("input"), QStringLiteral("tap"),
                            QString::number(x), QString::number(y)},
                           4000, [cb = std::move(callback)](const AdbCommandResult& res) {
                               if (cb) cb(res.success, res.errorString);
                           });
}

QString AdbManager::shellQuote(const QString& arg) {
    QString escaped = arg;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

} // namespace dl
