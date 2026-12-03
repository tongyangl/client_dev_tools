#pragma once

#include "adb/AdbClient.h"
#include "adb/AdbCommandRunner.h"
#include "core/DeviceInfo.h"

#include <QHash>
#include <QObject>
#include <QVector>

#include <functional>

namespace dl {

class AdbManager : public QObject {
    Q_OBJECT
public:
    explicit AdbManager(QObject* parent = nullptr);
    ~AdbManager() override;

    void setAdbPath(const QString& path);
    QString adbPath() const { return m_runner->adbPath(); }
    AdbCommandRunner* runner() const { return m_runner; }

    void start();
    void stop();

    QVector<DeviceInfo> devices() const;
    DeviceInfo deviceBySerial(const QString& serial) const;

    void restartAdbServerAsync(std::function<void(bool ok, const QString& detail)> callback);
    void refreshDeviceMetadata(const QString& serial);
    void queryForegroundActivity(const QString& serial,
                                 std::function<void(const QString& pkg, const QString& activity)> callback);
    void queryPid(const QString& serial, const QString& packageName,
                  std::function<void(const QString& pid)> callback);

    void installApk(const QString& serial, const QString& apkPath,
                    std::function<void(bool ok, const QString& output)> callback);
    void clearAppData(const QString& serial, const QString& packageName,
                      std::function<void(bool ok, const QString& output)> callback);
    void forceStopApp(const QString& serial, const QString& packageName,
                      std::function<void(bool ok, const QString& output)> callback);
    void captureScreenshot(const QString& serial, const QString& savePath,
                           std::function<void(bool ok, const QString& detail)> callback);

    void setLayoutBounds(const QString& serial, bool enabled,
                         std::function<void(bool ok, const QString& detail)> callback);
    void setGpuOverdraw(const QString& serial, bool enabled,
                        std::function<void(bool ok, const QString& detail)> callback);
    void setAnimationScale(const QString& serial, double scale,
                           std::function<void(bool ok, const QString& detail)> callback);

    void openDeepLink(const QString& serial, const QString& uri,
                      std::function<void(bool ok, const QString& detail)> callback);
    void startActivity(const QString& serial, const QString& component,
                       std::function<void(bool ok, const QString& detail)> callback);
    void sendKeyEvent(const QString& serial, int keyCode,
                      std::function<void(bool ok, const QString& detail)> callback = {});
    void sendTap(const QString& serial, int x, int y,
                 std::function<void(bool ok, const QString& detail)> callback = {});

signals:
    void devicesChanged(const QVector<dl::DeviceInfo>& devices);
    void logMessage(const QString& message);
    void daemonErrorDetected(const QString& summary);

private slots:
    void onRawDevicesUpdated(const QVector<QPair<QString, QString>>& rawList);

private:
    static QString shellQuote(const QString& arg);

    AdbClient* m_client = nullptr;
    AdbCommandRunner* m_runner = nullptr;
    QHash<QString, DeviceInfo> m_devices;
    QStringList m_deviceOrder;
    bool m_started = false;
    bool m_restarting = false;
};

} // namespace dl
