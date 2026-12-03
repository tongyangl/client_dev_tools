#pragma once

#include "core/DeviceInfo.h"
#include "ios/UsbmuxClient.h"

#include <QHash>
#include <QObject>
#include <QVector>

#include <functional>

class QTimer;

namespace dl {

class IosDeviceManager : public QObject {
    Q_OBJECT
public:
    explicit IosDeviceManager(QObject* parent = nullptr);
    ~IosDeviceManager() override;

    void setTools(const QString& devicectlPath, const QString& simctlPath);
    QString devicectlPath() const { return m_devicectlPath; }
    QString simctlPath() const { return m_simctlPath; }

    void start();
    void stop();

    QVector<DeviceInfo> devices() const;
    DeviceInfo deviceBySerial(const QString& serial) const;
    void updateRuntimeDisplayMetrics(const QString& serial, const QSize& screenSize, int densityDpi);
    void updateRuntimeForeground(const QString& serial, const QString& bundleId, const QString& viewController);

    // Pure parsers (unit-tested directly)
    static QVector<DeviceInfo> parseDevicectlJson(const QByteArray& rawJson);
    static QVector<DeviceInfo> parseSimctlBootedJson(const QByteArray& rawJson);
    static QVector<DeviceInfo> mergeDeviceSources(const QVector<DeviceInfo>& devicectlDevices,
                                                  const QVector<DeviceInfo>& simctlDevices,
                                                  const QVector<UsbmuxDevice>& usbmuxDevices);
    static void applyDefaultMetricsForModel(const QString& modelIdOrName, QSize& outSize, int& outDpi);

    // Operations
    void installApp(const DeviceInfo& device, const QString& appOrIpaPath,
                    std::function<void(bool ok, const QString& detail)> callback);
    void openDeepLink(const DeviceInfo& device, const QString& uri,
                      std::function<void(bool ok, const QString& detail)> callback);
    void forceStopApp(const DeviceInfo& device, const QString& bundleId,
                      std::function<void(bool ok, const QString& detail)> callback);
    void captureSimulatorScreenshot(const QString& udid, const QString& savePath,
                                    std::function<void(bool ok, const QString& detail)> callback);
    void setSimulatorClipboard(const QString& udid, const QString& text,
                               std::function<void(bool ok, const QString& detail)> callback);

signals:
    void devicesChanged(const QVector<dl::DeviceInfo>& devices);
    void logMessage(const QString& message);

private slots:
    void pollDevices();

private:
    void runProcessAsync(const QString& program, const QStringList& args, int timeoutMs,
                         std::function<void(bool ok, const QByteArray& out, const QByteArray& err)> cb,
                         const QByteArray& stdinData = {});

    QString m_devicectlPath;
    QString m_simctlPath;
    QTimer* m_pollTimer = nullptr;
    QHash<QString, DeviceInfo> m_devices;
    QStringList m_order;
    bool m_started = false;
    bool m_pollInFlight = false;
};

} // namespace dl
