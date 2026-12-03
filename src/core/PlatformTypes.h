#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace dl {

enum class DevicePlatform {
    Android = 0,
    HarmonyNext = 1,
    iOS = 2,
};

struct InspectorEngineOption {
    QString id;
    QString label;
    QString description;
};

struct PlatformCapabilities {
    DevicePlatform platform = DevicePlatform::Android;

    bool hasRealtimeVideoStream = true;
    bool supportsRemoteTouchControl = true;
    bool supportsBidirectionalClipboard = false;
    bool supportsRuntimeViewEdit = false;
    bool supportsQuickHideView = false;
    bool supportsFragmentTree = false;
    bool supportsLayoutBoundsSwitch = false;
    bool supportsGpuOverdrawSwitch = false;
    bool supportsAnimScaleSwitch = false;
    bool supportsAdbServerRestart = false;
    bool supportsDowngradeAllPackages = false;

    QString platformBadge;
    QString osDisplayName;
    QString logToolName;
    QStringList packageExtensions;
    QString packageTerm;
    QString pageTerm;
    QString densityUnit;
    QString primaryLocatorLabel;
    QString secondaryLocatorLabel;
    QVector<InspectorEngineOption> inspectorEngines;

    static PlatformCapabilities forPlatform(DevicePlatform platform) {
        PlatformCapabilities cap;
        cap.platform = platform;

        switch (platform) {
        case DevicePlatform::Android:
            cap.hasRealtimeVideoStream = true;
            cap.supportsRemoteTouchControl = true;
            cap.supportsBidirectionalClipboard = true;
            cap.supportsRuntimeViewEdit = true;
            cap.supportsQuickHideView = true;
            cap.supportsFragmentTree = true;
            cap.supportsLayoutBoundsSwitch = true;
            cap.supportsGpuOverdrawSwitch = true;
            cap.supportsAnimScaleSwitch = true;
            cap.supportsAdbServerRestart = true;
            cap.supportsDowngradeAllPackages = true;
            cap.platformBadge = QStringLiteral("Android");
            cap.osDisplayName = QStringLiteral("Android");
            cap.logToolName = QStringLiteral("Logcat");
            cap.packageExtensions = {QStringLiteral(".apk")};
            cap.packageTerm = QStringLiteral("包名");
            cap.pageTerm = QStringLiteral("Activity");
            cap.densityUnit = QStringLiteral("dp");
            cap.primaryLocatorLabel = QStringLiteral("UiAutomator");
            cap.secondaryLocatorLabel = QStringLiteral("Espresso");
            cap.inspectorEngines = {
                {QStringLiteral("auto"), QStringLiteral("自动（CodeLocator 优先）"),
                 QStringLiteral("优先尝试 CodeLocator，失败依次回退 UIAutomator 与 Dumpsys")},
                {QStringLiteral("codelocator"), QStringLiteral("CodeLocator"),
                 QStringLiteral("通过 CodeLocator 广播读取完整 View 树并支持运行时编辑")},
                {QStringLiteral("uiautomator"), QStringLiteral("UIAutomator"),
                 QStringLiteral("使用系统 uiautomator dump 抓取无障碍层级树")},
            };
            break;

        case DevicePlatform::HarmonyNext:
            cap.hasRealtimeVideoStream = false;
            cap.supportsRemoteTouchControl = true;
            cap.supportsBidirectionalClipboard = false;
            cap.supportsRuntimeViewEdit = false;
            cap.supportsQuickHideView = false;
            cap.supportsFragmentTree = false;
            cap.supportsLayoutBoundsSwitch = true;
            cap.supportsGpuOverdrawSwitch = false;
            cap.supportsAnimScaleSwitch = false;
            cap.supportsAdbServerRestart = false;
            cap.supportsDowngradeAllPackages = false;
            cap.platformBadge = QStringLiteral("Harmony");
            cap.osDisplayName = QStringLiteral("HarmonyOS NEXT");
            cap.logToolName = QStringLiteral("HiLog");
            cap.packageExtensions = {QStringLiteral(".hap"), QStringLiteral(".hsp")};
            cap.packageTerm = QStringLiteral("Bundle");
            cap.pageTerm = QStringLiteral("Ability");
            cap.densityUnit = QStringLiteral("vp");
            cap.primaryLocatorLabel = QStringLiteral("Hypium (ON)");
            cap.secondaryLocatorLabel = QStringLiteral("Hypium (BY)");
            cap.inspectorEngines = {
                {QStringLiteral("auto"), QStringLiteral("自动（UITest 优先）"),
                 QStringLiteral("优先 UITest JSON 抓树，失败回退 ArkUI Hidumper")},
                {QStringLiteral("uitest"), QStringLiteral("UITest JSON"),
                 QStringLiteral("使用 uitest dumpLayout 抓取鸿蒙组件树")},
                {QStringLiteral("hidumper_arkui"), QStringLiteral("ArkUI Hidumper"),
                 QStringLiteral("使用 hidumper WindowManagerService -element 解析 ArkUI 树")},
            };
            break;

        case DevicePlatform::iOS:
            cap.hasRealtimeVideoStream = true;
            cap.supportsRemoteTouchControl = true;
            cap.supportsBidirectionalClipboard = false;
            cap.supportsRuntimeViewEdit = true;
            cap.supportsQuickHideView = true;
            cap.supportsFragmentTree = false;
            cap.supportsLayoutBoundsSwitch = false;
            cap.supportsGpuOverdrawSwitch = false;
            cap.supportsAnimScaleSwitch = false;
            cap.supportsAdbServerRestart = false;
            cap.supportsDowngradeAllPackages = false;
            cap.platformBadge = QStringLiteral("iOS");
            cap.osDisplayName = QStringLiteral("iOS");
            cap.logToolName = QStringLiteral("Syslog");
            cap.packageExtensions = {QStringLiteral(".ipa"), QStringLiteral(".app")};
            cap.packageTerm = QStringLiteral("Bundle ID");
            cap.pageTerm = QStringLiteral("ViewController");
            cap.densityUnit = QStringLiteral("pt");
            cap.primaryLocatorLabel = QStringLiteral("XCUITest");
            cap.secondaryLocatorLabel = QStringLiteral("Predicate");
            cap.inspectorEngines = {
                {QStringLiteral("auto"), QStringLiteral("自动（Lookin）"),
                 QStringLiteral("自动按真机 USB 或模拟器本地端口连接 LookinServer")},
                {QStringLiteral("lookin_usb"), QStringLiteral("Lookin USB"),
                 QStringLiteral("经 usbmuxd 扫描 47175..47179 端口连接真机 LookinServer")},
                {QStringLiteral("lookin_sim"), QStringLiteral("Lookin 模拟器"),
                 QStringLiteral("扫描本机 47164..47169 端口连接模拟器 LookinServer")},
            };
            break;
        }
        return cap;
    }

    bool supportsPackageFile(const QString& filePath) const {
        const QString lower = filePath.toLower();
        for (const QString& ext : packageExtensions) {
            if (lower.endsWith(ext)) {
                return true;
            }
        }
        return false;
    }
};

inline QString platformKey(DevicePlatform platform) {
    switch (platform) {
    case DevicePlatform::Android:
        return QStringLiteral("android");
    case DevicePlatform::HarmonyNext:
        return QStringLiteral("harmony");
    case DevicePlatform::iOS:
        return QStringLiteral("ios");
    }
    return QStringLiteral("android");
}

} // namespace dl
