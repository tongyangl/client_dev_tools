#include "ios/IosDeviceManager.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

#include <memory>
#include <thread>

namespace dl {

IosDeviceManager::IosDeviceManager(QObject* parent)
    : QObject(parent),
      m_pollTimer(new QTimer(this)) {
    m_pollTimer->setInterval(2600);
    connect(m_pollTimer, &QTimer::timeout, this, &IosDeviceManager::pollDevices);
}

IosDeviceManager::~IosDeviceManager() {
    stop();
}

void IosDeviceManager::setTools(const QString& devicectlPath, const QString& simctlPath) {
    m_devicectlPath = devicectlPath;
    m_simctlPath = simctlPath;
}

void IosDeviceManager::start() {
    if (m_started) return;
    m_started = true;
    pollDevices();
    m_pollTimer->start();
}

void IosDeviceManager::stop() {
    m_started = false;
    m_pollTimer->stop();
}

QVector<DeviceInfo> IosDeviceManager::devices() const {
    QVector<DeviceInfo> out;
    out.reserve(m_order.size());
    for (const QString& s : m_order) {
        auto it = m_devices.constFind(s);
        if (it != m_devices.constEnd()) out.push_back(it.value());
    }
    return out;
}

DeviceInfo IosDeviceManager::deviceBySerial(const QString& serial) const {
    return m_devices.value(serial);
}

void IosDeviceManager::updateRuntimeDisplayMetrics(const QString& serial, const QSize& screenSize, int densityDpi) {
    auto it = m_devices.find(serial);
    if (it == m_devices.end()) return;
    bool changed = false;
    if (!screenSize.isEmpty() && it->screenSize != screenSize) {
        it->screenSize = screenSize;
        changed = true;
    }
    if (densityDpi >= 160 && densityDpi <= 960 && it->densityDpi != densityDpi) {
        it->densityDpi = densityDpi;
        changed = true;
    }
    if (changed) emit devicesChanged(devices());
}

void IosDeviceManager::updateRuntimeForeground(const QString& serial, const QString& bundleId,
                                               const QString& viewController) {
    auto it = m_devices.find(serial);
    if (it == m_devices.end()) return;
    bool changed = false;
    if (!bundleId.isEmpty() && it->currentPackage != bundleId) {
        it->currentPackage = bundleId;
        changed = true;
    }
    if (!viewController.isEmpty() && it->currentActivity != viewController) {
        it->currentActivity = viewController;
        changed = true;
    }
    if (changed) emit devicesChanged(devices());
}

void IosDeviceManager::applyDefaultMetricsForModel(const QString& modelIdOrName, QSize& outSize, int& outDpi) {
    const QString s = modelIdOrName.toLower();
    // Built-in iPhone 12-17 model table (physical px + scale*160)
    if (s.contains(QStringLiteral("iphone17,2")) || s.contains(QStringLiteral("16 pro max")) ||
        s.contains(QStringLiteral("17 pro max"))) {
        outSize = QSize(1320, 2868); outDpi = 480;
    } else if (s.contains(QStringLiteral("iphone17,1")) || s.contains(QStringLiteral("16 pro")) ||
               s.contains(QStringLiteral("17 pro"))) {
        outSize = QSize(1206, 2622); outDpi = 480;
    } else if (s.contains(QStringLiteral("15 pro max")) || s.contains(QStringLiteral("14 pro max")) ||
               s.contains(QStringLiteral("15 plus")) || s.contains(QStringLiteral("16 plus")) ||
               s.contains(QStringLiteral("iphone16,2")) || s.contains(QStringLiteral("iphone15,3")) ||
               s.contains(QStringLiteral("iphone15,5")) || s.contains(QStringLiteral("iphone17,4"))) {
        outSize = QSize(1290, 2796); outDpi = 480;
    } else if (s.contains(QStringLiteral("15 pro")) || s.contains(QStringLiteral("14 pro")) ||
               s.contains(QStringLiteral("iphone 15")) || s.contains(QStringLiteral("iphone 16")) ||
               s.contains(QStringLiteral("iphone16,1")) || s.contains(QStringLiteral("iphone15,2")) ||
               s.contains(QStringLiteral("iphone15,4")) || s.contains(QStringLiteral("iphone17,3"))) {
        outSize = QSize(1179, 2556); outDpi = 480;
    } else if (s.contains(QStringLiteral("14 plus")) || s.contains(QStringLiteral("13 pro max")) ||
               s.contains(QStringLiteral("12 pro max")) || s.contains(QStringLiteral("iphone14,8")) ||
               s.contains(QStringLiteral("iphone14,3")) || s.contains(QStringLiteral("iphone13,4"))) {
        outSize = QSize(1284, 2778); outDpi = 480;
    } else if (s.contains(QStringLiteral("iphone 14")) || s.contains(QStringLiteral("iphone 13")) ||
               s.contains(QStringLiteral("iphone 12")) || s.contains(QStringLiteral("iphone14,")) ||
               s.contains(QStringLiteral("iphone13,"))) {
        outSize = QSize(1170, 2532); outDpi = 480;
    } else if (s.contains(QStringLiteral("se"))) {
        outSize = QSize(750, 1334); outDpi = 320;
    } else if (s.contains(QStringLiteral("ipad"))) {
        outSize = QSize(1640, 2360); outDpi = 320;
    } else if (outDpi <= 0) {
        outDpi = 480;
    }
}

QVector<DeviceInfo> IosDeviceManager::parseDevicectlJson(const QByteArray& rawJson) {
    QVector<DeviceInfo> result;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return result;

    const QJsonArray devicesArr = doc.object().value(QStringLiteral("result"))
                                      .toObject().value(QStringLiteral("devices")).toArray();
    for (const QJsonValue& val : devicesArr) {
        const QJsonObject obj = val.toObject();
        const QJsonObject conn = obj.value(QStringLiteral("connectionProperties")).toObject();
        const QJsonObject devProps = obj.value(QStringLiteral("deviceProperties")).toObject();
        const QJsonObject hwProps = obj.value(QStringLiteral("hardwareProperties")).toObject();

        const QString transport = conn.value(QStringLiteral("transportType")).toString().toLower();
        const QString tunnelState = conn.value(QStringLiteral("tunnelState")).toString().toLower();
        const QString pairingState = conn.value(QStringLiteral("pairingState")).toString().toLower();

        // Filter out offline Wi-Fi devices
        const bool isUsb = (transport == QStringLiteral("wired") || transport == QStringLiteral("usb"));
        const bool isConnected = (tunnelState == QStringLiteral("connected") ||
                                  tunnelState == QStringLiteral("available") || isUsb);
        if (!isUsb && !isConnected) {
            continue;
        }

        const QString udid = hwProps.value(QStringLiteral("udid")).toString().trimmed();
        const QString identifier = obj.value(QStringLiteral("identifier")).toString().trimmed();
        const QString serial = !udid.isEmpty() ? udid : identifier;
        if (serial.isEmpty()) continue;

        DeviceInfo info;
        info.platform = DevicePlatform::iOS;
        info.serial = serial;
        info.iosUdid = !udid.isEmpty() ? udid : serial;
        info.isSimulator = false;
        info.state = (pairingState == QStringLiteral("unpaired")) ? QStringLiteral("unpaired")
                                                                  : QStringLiteral("device");
        info.model = devProps.value(QStringLiteral("name")).toString().trimmed();
        info.product = hwProps.value(QStringLiteral("productType")).toString().trimmed();
        if (info.model.isEmpty()) {
            info.model = hwProps.value(QStringLiteral("marketingName")).toString().trimmed();
        }
        info.androidVersion = devProps.value(QStringLiteral("osVersionNumber")).toString().trimmed();
        info.densityDpi = 480;
        applyDefaultMetricsForModel(!info.product.isEmpty() ? info.product : info.model,
                                    info.screenSize, info.densityDpi);

        result.push_back(std::move(info));
    }
    return result;
}

QVector<DeviceInfo> IosDeviceManager::parseSimctlBootedJson(const QByteArray& rawJson) {
    QVector<DeviceInfo> result;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return result;

    const QJsonObject devicesMap = doc.object().value(QStringLiteral("devices")).toObject();
    for (auto it = devicesMap.constBegin(); it != devicesMap.constEnd(); ++it) {
        const QString runtimeKey = it.key();
        if (!runtimeKey.contains(QStringLiteral("iOS"), Qt::CaseInsensitive)) continue;

        QString osVer;
        const qsizetype iosPos = runtimeKey.indexOf(QStringLiteral("iOS-"));
        if (iosPos >= 0) {
            osVer = runtimeKey.mid(iosPos + 4).replace(QLatin1Char('-'), QLatin1Char('.'));
        }

        const QJsonArray arr = it.value().toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject d = v.toObject();
            if (d.value(QStringLiteral("state")).toString().compare(QStringLiteral("Booted"), Qt::CaseInsensitive) != 0) {
                continue;
            }
            const QString udid = d.value(QStringLiteral("udid")).toString().trimmed();
            if (udid.isEmpty()) continue;

            DeviceInfo info;
            info.platform = DevicePlatform::iOS;
            info.serial = udid;
            info.iosUdid = udid;
            info.isSimulator = true;
            info.state = QStringLiteral("device");
            info.model = d.value(QStringLiteral("name")).toString().trimmed();
            info.androidVersion = osVer;
            info.densityDpi = 480;
            applyDefaultMetricsForModel(info.model, info.screenSize, info.densityDpi);
            result.push_back(std::move(info));
        }
    }
    return result;
}

QVector<DeviceInfo> IosDeviceManager::mergeDeviceSources(const QVector<DeviceInfo>& devicectlDevices,
                                                         const QVector<DeviceInfo>& simctlDevices,
                                                         const QVector<UsbmuxDevice>& usbmuxDevices) {
    QVector<DeviceInfo> merged;
    QHash<QString, int> idxByNormUdid;

    auto addUnique = [&](const DeviceInfo& d) {
        const QString norm = UsbmuxClient::normalizeUdid(!d.iosUdid.isEmpty() ? d.iosUdid : d.serial);
        if (norm.isEmpty() || idxByNormUdid.contains(norm)) return;
        idxByNormUdid.insert(norm, merged.size());
        merged.push_back(d);
    };

    for (const auto& d : devicectlDevices) addUnique(d);
    for (const auto& d : simctlDevices) addUnique(d);

    for (const auto& u : usbmuxDevices) {
        const QString norm = UsbmuxClient::normalizeUdid(u.udid);
        if (norm.isEmpty() || idxByNormUdid.contains(norm)) continue;
        DeviceInfo info;
        info.platform = DevicePlatform::iOS;
        info.serial = u.udid;
        info.iosUdid = u.udid;
        info.isSimulator = false;
        info.state = QStringLiteral("unpaired");
        info.model = QStringLiteral("iOS USB Device");
        info.densityDpi = 480;
        idxByNormUdid.insert(norm, merged.size());
        merged.push_back(std::move(info));
    }

    return merged;
}

void IosDeviceManager::runProcessAsync(
    const QString& program, const QStringList& args, int timeoutMs,
    std::function<void(bool, const QByteArray&, const QByteArray&)> cb,
    const QByteArray& stdinData) {
    if (program.isEmpty()) {
        if (cb) cb(false, {}, QByteArray("工具路径未配置"));
        return;
    }

    auto* proc = new QProcess(this);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    auto done = std::make_shared<bool>(false);
    auto fn = std::make_shared<std::function<void(bool, const QByteArray&, const QByteArray&)>>(std::move(cb));

    auto finishOnce = [proc, timer, done, fn](bool ok, const QByteArray& out, const QByteArray& err) {
        if (*done) return;
        *done = true;
        timer->stop();
        if (*fn) (*fn)(ok, out, err);
        proc->deleteLater();
    };

    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [proc, finishOnce](int code, QProcess::ExitStatus status) {
                finishOnce(status == QProcess::NormalExit && code == 0,
                           proc->readAllStandardOutput(), proc->readAllStandardError());
            });
    connect(proc, &QProcess::errorOccurred, this, [proc, finishOnce](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            finishOnce(false, {}, proc->errorString().toUtf8());
        }
    });
    connect(timer, &QTimer::timeout, this, [proc, finishOnce]() {
        proc->kill();
        finishOnce(false, proc->readAllStandardOutput(), QByteArray("命令超时"));
    });

    timer->start(timeoutMs);
    proc->start(program, args);
    if (!stdinData.isEmpty() && proc->waitForStarted(1000)) {
        proc->write(stdinData);
        proc->closeWriteChannel();
    }
}

void IosDeviceManager::pollDevices() {
    if (!m_started || m_pollInFlight) return;
    m_pollInFlight = true;

    struct PollState {
        bool devDone = false;
        bool simDone = false;
        bool usbDone = false;
        QVector<DeviceInfo> devList;
        QVector<DeviceInfo> simList;
        QVector<UsbmuxDevice> usbList;
    };
    auto state = std::make_shared<PollState>();
    QPointer<IosDeviceManager> guard(this);

    auto tryFinalize = [guard, state]() {
        if (!guard) return;
        if (!state->devDone || !state->simDone || !state->usbDone) return;
        guard->m_pollInFlight = false;
        if (!guard->m_started) return;

        QVector<DeviceInfo> merged = mergeDeviceSources(state->devList, state->simList, state->usbList);
        QHash<QString, DeviceInfo> next;
        QStringList order;
        for (DeviceInfo& d : merged) {
            // Preserve runtime-discovered screenSize / densityDpi / foreground across polls
            auto prev = guard->m_devices.constFind(d.serial);
            if (prev != guard->m_devices.constEnd()) {
                if (!prev->screenSize.isEmpty()) d.screenSize = prev->screenSize;
                if (prev->densityDpi > 0) d.densityDpi = prev->densityDpi;
                if (!prev->currentPackage.isEmpty()) d.currentPackage = prev->currentPackage;
                if (!prev->currentActivity.isEmpty()) d.currentActivity = prev->currentActivity;
            }
            order << d.serial;
            next.insert(d.serial, d);
        }

        const bool changed = (order != guard->m_order || next != guard->m_devices);
        guard->m_devices = std::move(next);
        guard->m_order = std::move(order);
        if (changed) {
            emit guard->devicesChanged(guard->devices());
        }
    };

    if (!m_devicectlPath.isEmpty()) {
        runProcessAsync(m_devicectlPath,
                        {QStringLiteral("list"), QStringLiteral("devices"),
                         QStringLiteral("--json-output"), QStringLiteral("-")},
                        4500, [state, tryFinalize](bool ok, const QByteArray& out, const QByteArray&) {
                            if (ok) state->devList = parseDevicectlJson(out);
                            state->devDone = true;
                            tryFinalize();
                        });
    } else {
        state->devDone = true;
    }

    if (!m_simctlPath.isEmpty()) {
        runProcessAsync(m_simctlPath,
                        {QStringLiteral("list"), QStringLiteral("devices"),
                         QStringLiteral("booted"), QStringLiteral("--json")},
                        3000, [state, tryFinalize](bool ok, const QByteArray& out, const QByteArray&) {
                            if (ok) state->simList = parseSimctlBootedJson(out);
                            state->simDone = true;
                            tryFinalize();
                        });
    } else {
        state->simDone = true;
    }

    std::thread([guard, state, tryFinalize]() {
        QVector<UsbmuxDevice> usb = UsbmuxClient::listUsbDevices();
        if (!guard) return;
        QMetaObject::invokeMethod(
            guard.data(),
            [state, usb = std::move(usb), tryFinalize]() mutable {
                state->usbList = std::move(usb);
                state->usbDone = true;
                tryFinalize();
            },
            Qt::QueuedConnection);
    }).detach();
}

void IosDeviceManager::installApp(const DeviceInfo& device, const QString& appOrIpaPath,
                                  std::function<void(bool, const QString&)> callback) {
    if (device.isSimulator) {
        runProcessAsync(m_simctlPath,
                        {QStringLiteral("install"), device.iosUdid, appOrIpaPath}, 120000,
                        [cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) {
                            const QString msg = QString::fromUtf8(out + err).trimmed();
                            if (cb) cb(ok, msg.isEmpty() ? (ok ? QStringLiteral("安装成功") : QStringLiteral("安装失败")) : msg);
                        });
    } else {
        runProcessAsync(m_devicectlPath,
                        {QStringLiteral("device"), QStringLiteral("install"), QStringLiteral("app"),
                         QStringLiteral("--device"), device.iosUdid, appOrIpaPath},
                        180000,
                        [cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) {
                            const QString msg = QString::fromUtf8(out + err).trimmed();
                            if (cb) cb(ok, msg.isEmpty() ? (ok ? QStringLiteral("安装成功") : QStringLiteral("安装失败")) : msg);
                        });
    }
}

void IosDeviceManager::openDeepLink(const DeviceInfo& device, const QString& uri,
                                    std::function<void(bool, const QString&)> callback) {
    if (device.isSimulator) {
        runProcessAsync(m_simctlPath,
                        {QStringLiteral("openurl"), device.iosUdid, uri}, 15000,
                        [cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) {
                            const QString msg = QString::fromUtf8(out + err).trimmed();
                            if (cb) cb(ok, msg.isEmpty() ? (ok ? QStringLiteral("已跳转") : QStringLiteral("跳转失败")) : msg);
                        });
    } else {
        runProcessAsync(m_devicectlPath,
                        {QStringLiteral("device"), QStringLiteral("process"), QStringLiteral("launch"),
                         QStringLiteral("--device"), device.iosUdid,
                         QStringLiteral("--payload-url"), uri},
                        20000,
                        [cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) {
                            const QString msg = QString::fromUtf8(out + err).trimmed();
                            if (cb) cb(ok, msg.isEmpty() ? (ok ? QStringLiteral("已跳转") : QStringLiteral("跳转失败")) : msg);
                        });
    }
}

void IosDeviceManager::forceStopApp(const DeviceInfo& device, const QString& bundleId,
                                    std::function<void(bool, const QString&)> callback) {
    if (bundleId.trimmed().isEmpty()) {
        if (callback) callback(false, QStringLiteral("缺少 Bundle ID"));
        return;
    }
    if (device.isSimulator) {
        runProcessAsync(m_simctlPath,
                        {QStringLiteral("terminate"), device.iosUdid, bundleId}, 10000,
                        [cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) {
                            if (cb) cb(ok, ok ? QStringLiteral("已终止模拟器应用") : QString::fromUtf8(out + err).trimmed());
                        });
        return;
    }

    // Physical device: query processes JSON to match executable path -> PID -> SIGKILL
    runProcessAsync(
        m_devicectlPath,
        {QStringLiteral("device"), QStringLiteral("info"), QStringLiteral("processes"),
         QStringLiteral("--device"), device.iosUdid, QStringLiteral("--json-output"), QStringLiteral("-")},
        10000,
        [this, device, bundleId, cb = std::move(callback)](bool ok, const QByteArray& out, const QByteArray& err) mutable {
            if (!ok) {
                if (cb) cb(false, QString::fromUtf8(err).trimmed());
                return;
            }
            const QJsonDocument doc = QJsonDocument::fromJson(out);
            const QJsonArray procs = doc.object().value(QStringLiteral("result"))
                                         .toObject().value(QStringLiteral("runningProcesses")).toArray();
            int targetPid = -1;
            for (const QJsonValue& v : procs) {
                const QJsonObject p = v.toObject();
                const QString exe = p.value(QStringLiteral("executable")).toString();
                if (exe.contains(bundleId, Qt::CaseInsensitive)) {
                    targetPid = p.value(QStringLiteral("processIdentifier")).toInt(-1);
                    break;
                }
            }
            if (targetPid <= 0) {
                if (cb) cb(false, QStringLiteral("未找到匹配 %1 的运行中进程").arg(bundleId));
                return;
            }
            runProcessAsync(m_devicectlPath,
                            {QStringLiteral("device"), QStringLiteral("process"), QStringLiteral("signal"),
                             QStringLiteral("--device"), device.iosUdid,
                             QStringLiteral("--pid"), QString::number(targetPid),
                             QStringLiteral("--signal"), QStringLiteral("SIGKILL")},
                            8000,
                            [cb = std::move(cb)](bool killOk, const QByteArray&, const QByteArray& kErr) {
                                if (cb) cb(killOk, killOk ? QStringLiteral("已发送 SIGKILL") : QString::fromUtf8(kErr).trimmed());
                            });
        });
}

void IosDeviceManager::captureSimulatorScreenshot(const QString& udid, const QString& savePath,
                                                  std::function<void(bool, const QString&)> callback) {
    runProcessAsync(m_simctlPath,
                    {QStringLiteral("io"), udid, QStringLiteral("screenshot"), savePath}, 10000,
                    [savePath, cb = std::move(callback)](bool ok, const QByteArray&, const QByteArray& err) {
                        if (cb) cb(ok, ok ? savePath : QString::fromUtf8(err).trimmed());
                    });
}

void IosDeviceManager::setSimulatorClipboard(const QString& udid, const QString& text,
                                             std::function<void(bool, const QString&)> callback) {
    runProcessAsync(m_simctlPath,
                    {QStringLiteral("pbcopy"), udid}, 5000,
                    [cb = std::move(callback)](bool ok, const QByteArray&, const QByteArray& err) {
                        if (cb) cb(ok, ok ? QStringLiteral("已写入模拟器剪贴板") : QString::fromUtf8(err).trimmed());
                    },
                    text.toUtf8());
}

} // namespace dl
