#pragma once

#include "core/DeviceInfo.h"
#include "hdc/HdcCommandRunner.h"

#include <QHash>
#include <QObject>
#include <QVector>

#include <functional>

class QTimer;

namespace dl {

class HdcManager : public QObject {
    Q_OBJECT
public:
    explicit HdcManager(QObject* parent = nullptr);
    ~HdcManager() override;

    void setHdcPath(const QString& path);
    QString hdcPath() const { return m_runner->hdcPath(); }
    HdcCommandRunner* runner() const { return m_runner; }

    void start();
    void stop();

    QVector<DeviceInfo> devices() const;
    DeviceInfo deviceByTarget(const QString& target) const;
    void updateDeviceDisplayMetrics(const QString& target, const QSize& screenSize, int densityDpi);

    static QStringList parseListTargetsOutput(const QString& output);
    static void parseDisplayInfo(const QString& dumpText, QSize& outSize, int& outDensityDpi);

    void refreshDeviceMetadata(const QString& target);
    void installHap(const QString& target, const QString& hapPath,
                    std::function<void(bool ok, const QString& detail)> callback);
    void clearAppData(const QString& target, const QString& bundleName,
                      std::function<void(bool ok, const QString& detail)> callback);
    void forceStopApp(const QString& target, const QString& bundleName,
                      std::function<void(bool ok, const QString& detail)> callback);
    void setLayoutBounds(const QString& target, bool enabled,
                         std::function<void(bool ok, const QString& detail)> callback);
    void openDeepLink(const QString& target, const QString& uri,
                      std::function<void(bool ok, const QString& detail)> callback);
    void startAbility(const QString& target, const QString& bundleName, const QString& abilityName,
                      std::function<void(bool ok, const QString& detail)> callback);
    void captureScreenshot(const QString& target, const QString& savePath,
                           std::function<void(bool ok, const QString& detail)> callback);

    void shellClick(const QString& target, int x, int y);
    void shellSwipe(const QString& target, int x1, int y1, int x2, int y2, int speed = 1200);
    void shellKeyEvent(const QString& target, const QString& key);
    void shellInputText(const QString& target, const QString& text);

signals:
    void devicesChanged(const QVector<dl::DeviceInfo>& devices);
    void logMessage(const QString& message);

private slots:
    void pollTargets();

private:
    static QString shellQuote(const QString& s);

    HdcCommandRunner* m_runner = nullptr;
    QTimer* m_pollTimer = nullptr;
    QHash<QString, DeviceInfo> m_devices;
    QStringList m_order;
    bool m_started = false;
    bool m_pollInFlight = false;
};

} // namespace dl
