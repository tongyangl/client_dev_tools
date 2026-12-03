#pragma once

#include <QString>
#include <QVector>

namespace dl {

enum class CheckStatus {
    Ok = 0,
    Warning = 1,
    Missing = 2,
};

struct CheckItem {
    QString id;
    QString title;
    CheckStatus status = CheckStatus::Missing;
    bool required = false;
    QString path;
    QString detail;
    QString installHint;
};

struct EnvironmentReport {
    QVector<CheckItem> items;
    QString adbPath;
    QString hdcPath;
    QString iosDevicectlPath;
    QString iosSimctlPath;
    QString iosSyslogPath;
    QString scrcpyServerPath;
    QString scrcpyVersion;
    bool usbmuxdAvailable = false;
    bool adbDaemonReachable = false;
    bool ffmpegHwAvailable = false;

    bool hasAnyPlatformTool() const {
        return !adbPath.isEmpty() || !hdcPath.isEmpty() || !iosDevicectlPath.isEmpty() ||
               !iosSimctlPath.isEmpty() || usbmuxdAvailable;
    }

    bool hasMissingRequired() const {
        if (!hasAnyPlatformTool()) {
            return true;
        }
        for (const CheckItem& item : items) {
            if (item.required && item.status == CheckStatus::Missing) {
                return true;
            }
        }
        return false;
    }

    bool hasWarningsOrMissing() const {
        for (const CheckItem& item : items) {
            if (item.status != CheckStatus::Ok) {
                return true;
            }
        }
        return false;
    }
};

class EnvironmentChecker {
public:
    static EnvironmentReport runCheck();

    static QString findAdbPath(const QString& preferred = {});
    static QString findHdcPath(const QString& preferred = {});
    static QString findIosDevicectlPath(const QString& preferred = {});
    static QString findIosSimctlPath(const QString& preferred = {});
    static QString findIosSyslogPath(const QString& preferred = {});
    static QString findScrcpyServerPath(const QString& preferred = {});
    static bool isUsbmuxdAvailable();

    static QString detectScrcpyServerVersion(const QString& serverPath);
    static int parseScrcpyMajorVersion(const QString& versionStr);

    static bool isAdbDaemonReachable(int timeoutMs = 400);
    static bool isAdbDaemonError(const QString& stderrText);
    static QString summarizeAdbError(const QString& stderrText);
    static bool restartAdbServer(const QString& adbPath, QString* errorOut = nullptr);

    static bool checkFfmpegVideoToolbox(QString* detailOut = nullptr);
};

} // namespace dl
