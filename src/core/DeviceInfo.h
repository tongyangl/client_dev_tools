#pragma once

#include "core/PlatformTypes.h"

#include <QMetaType>
#include <QSize>
#include <QString>

namespace dl {

struct DeviceInfo {
    DevicePlatform platform = DevicePlatform::Android;
    QString serial;
    QString iosUdid;
    bool isSimulator = false;
    QString state; // device / offline / unauthorized / unpaired
    QString model;
    QString product;
    QString androidVersion; // OS version across platforms
    QSize screenSize;
    int densityDpi = 420;
    QString currentPackage;
    QString currentActivity;

    QString uniqueKey() const {
        if (serial.isEmpty()) {
            return {};
        }
        return platformKey(platform) + QLatin1Char(':') + serial;
    }

    QString platformBadge() const {
        if (platform == DevicePlatform::iOS && isSimulator) {
            return QStringLiteral("iOS Sim");
        }
        return PlatformCapabilities::forPlatform(platform).platformBadge;
    }

    double densityScale() const {
        return densityDpi > 0 ? static_cast<double>(densityDpi) / 160.0 : 2.625;
    }

    bool isOnline() const {
        return state == QStringLiteral("device");
    }

    QString displayName() const {
        if (!model.isEmpty()) {
            return model;
        }
        if (!product.isEmpty()) {
            return product;
        }
        return serial;
    }

    PlatformCapabilities capabilities() const {
        return PlatformCapabilities::forPlatform(platform);
    }

    bool operator==(const DeviceInfo& other) const {
        return platform == other.platform &&
               serial == other.serial &&
               iosUdid == other.iosUdid &&
               isSimulator == other.isSimulator &&
               state == other.state &&
               model == other.model &&
               product == other.product &&
               androidVersion == other.androidVersion &&
               screenSize == other.screenSize &&
               densityDpi == other.densityDpi &&
               currentPackage == other.currentPackage &&
               currentActivity == other.currentActivity;
    }

    bool operator!=(const DeviceInfo& other) const {
        return !(*this == other);
    }
};

} // namespace dl

Q_DECLARE_METATYPE(dl::DeviceInfo)
Q_DECLARE_METATYPE(dl::DevicePlatform)
