#include "core/AppConfig.h"

#include <algorithm>

namespace dl {

AppConfig& AppConfig::instance() {
    static AppConfig s_instance;
    return s_instance;
}

AppConfig::AppConfig()
    : m_settings(QStringLiteral("DroidLens"), QStringLiteral("DroidLensMac")) {}

QString AppConfig::adbPath() const {
    return m_settings.value(QStringLiteral("paths/adb"), QString()).toString().trimmed();
}

void AppConfig::setAdbPath(const QString& path) {
    m_settings.setValue(QStringLiteral("paths/adb"), path.trimmed());
}

QString AppConfig::hdcPath() const {
    return m_settings.value(QStringLiteral("paths/hdc"), QString()).toString().trimmed();
}

void AppConfig::setHdcPath(const QString& path) {
    m_settings.setValue(QStringLiteral("paths/hdc"), path.trimmed());
}

QString AppConfig::iosDevicectlPath() const {
    return m_settings.value(QStringLiteral("paths/iosDevicectl"), QString()).toString().trimmed();
}

void AppConfig::setIosDevicectlPath(const QString& path) {
    m_settings.setValue(QStringLiteral("paths/iosDevicectl"), path.trimmed());
}

QString AppConfig::scrcpyServerPath() const {
    return m_settings.value(QStringLiteral("paths/scrcpyServer"), QString()).toString().trimmed();
}

void AppConfig::setScrcpyServerPath(const QString& path) {
    m_settings.setValue(QStringLiteral("paths/scrcpyServer"), path.trimmed());
}

int AppConfig::videoMaxSize() const {
    return m_settings.value(QStringLiteral("video/maxSize"), 1280).toInt();
}

void AppConfig::setVideoMaxSize(int maxSize) {
    m_settings.setValue(QStringLiteral("video/maxSize"), std::clamp(maxSize, 0, 4096));
}

int AppConfig::videoBitRate() const {
    return m_settings.value(QStringLiteral("video/bitRate"), 8000000).toInt();
}

void AppConfig::setVideoBitRate(int bitRate) {
    m_settings.setValue(QStringLiteral("video/bitRate"), std::clamp(bitRate, 500000, 64000000));
}

int AppConfig::videoMaxFps() const {
    return m_settings.value(QStringLiteral("video/maxFps"), 60).toInt();
}

void AppConfig::setVideoMaxFps(int maxFps) {
    m_settings.setValue(QStringLiteral("video/maxFps"), std::clamp(maxFps, 1, 120));
}

bool AppConfig::firstRunCheckCompleted() const {
    return m_settings.value(QStringLiteral("app/firstRunCheckDone"), false).toBool();
}

void AppConfig::setFirstRunCheckCompleted(bool completed) {
    m_settings.setValue(QStringLiteral("app/firstRunCheckDone"), completed);
}

bool AppConfig::freezeOnInspect() const {
    return m_settings.value(QStringLiteral("inspector/freezeOnInspect"), false).toBool();
}

void AppConfig::setFreezeOnInspect(bool freeze) {
    m_settings.setValue(QStringLiteral("inspector/freezeOnInspect"), freeze);
}

QString AppConfig::preferredEngine() const {
    return m_androidEngine;
}

void AppConfig::setPreferredEngine(const QString& engine) {
    const QString norm = engine.trimmed().toLower();
    if (norm == QStringLiteral("codelocator") || norm == QStringLiteral("uiautomator")) {
        m_androidEngine = norm;
    } else {
        m_androidEngine = QStringLiteral("auto");
    }
}

QString AppConfig::harmonyEngine() const {
    const QString norm = m_settings.value(QStringLiteral("inspector/harmonyEngine"), QStringLiteral("auto"))
                             .toString()
                             .trimmed()
                             .toLower();
    if (norm == QStringLiteral("uitest") || norm == QStringLiteral("hidumper_arkui")) {
        return norm;
    }
    return QStringLiteral("auto");
}

void AppConfig::setHarmonyEngine(const QString& engine) {
    const QString norm = engine.trimmed().toLower();
    if (norm == QStringLiteral("uitest") || norm == QStringLiteral("hidumper_arkui")) {
        m_settings.setValue(QStringLiteral("inspector/harmonyEngine"), norm);
    } else {
        m_settings.setValue(QStringLiteral("inspector/harmonyEngine"), QStringLiteral("auto"));
    }
}

QString AppConfig::iosEngine() const {
    const QString norm = m_settings.value(QStringLiteral("inspector/iosEngine"), QStringLiteral("auto"))
                             .toString()
                             .trimmed()
                             .toLower();
    if (norm == QStringLiteral("lookin_usb") || norm == QStringLiteral("lookin_sim")) {
        return norm;
    }
    return QStringLiteral("auto");
}

void AppConfig::setIosEngine(const QString& engine) {
    const QString norm = engine.trimmed().toLower();
    if (norm == QStringLiteral("lookin_usb") || norm == QStringLiteral("lookin_sim")) {
        m_settings.setValue(QStringLiteral("inspector/iosEngine"), norm);
    } else {
        m_settings.setValue(QStringLiteral("inspector/iosEngine"), QStringLiteral("auto"));
    }
}

bool AppConfig::iosSegmentedDragging() const {
    return m_settings.value(QStringLiteral("ios/segmentedDragging"), true).toBool();
}

void AppConfig::setIosSegmentedDragging(bool enabled) {
    m_settings.setValue(QStringLiteral("ios/segmentedDragging"), enabled);
}

bool AppConfig::clipboardAutoSync() const {
    return m_settings.value(QStringLiteral("clipboard/autoSync"), true).toBool();
}

void AppConfig::setClipboardAutoSync(bool enabled) {
    m_settings.setValue(QStringLiteral("clipboard/autoSync"), enabled);
}

QString AppConfig::themeMode() const {
    const QString mode = m_settings.value(QStringLiteral("ui/themeMode"), QStringLiteral("system"))
                             .toString()
                             .trimmed()
                             .toLower();
    if (mode == QStringLiteral("dark") || mode == QStringLiteral("light")) {
        return mode;
    }
    return QStringLiteral("system");
}

void AppConfig::setThemeMode(const QString& mode) {
    const QString norm = mode.trimmed().toLower();
    if (norm == QStringLiteral("dark") || norm == QStringLiteral("light")) {
        m_settings.setValue(QStringLiteral("ui/themeMode"), norm);
    } else {
        m_settings.setValue(QStringLiteral("ui/themeMode"), QStringLiteral("system"));
    }
}

QString AppConfig::layoutStyle() const {
    return m_settings.value(QStringLiteral("ui/layoutStyle"), QStringLiteral("studio")).toString();
}

void AppConfig::setLayoutStyle(const QString& style) {
    m_settings.setValue(QStringLiteral("ui/layoutStyle"), style);
}

bool AppConfig::showDeviceSidebar() const {
    return m_settings.value(QStringLiteral("ui/showDeviceSidebar"), true).toBool();
}

void AppConfig::setShowDeviceSidebar(bool show) {
    m_settings.setValue(QStringLiteral("ui/showDeviceSidebar"), show);
}

bool AppConfig::showViewTree() const {
    return m_settings.value(QStringLiteral("ui/showViewTree"), true).toBool();
}

void AppConfig::setShowViewTree(bool show) {
    m_settings.setValue(QStringLiteral("ui/showViewTree"), show);
}

bool AppConfig::showPropertyPanel() const {
    return m_settings.value(QStringLiteral("ui/showPropertyPanel"), true).toBool();
}

void AppConfig::setShowPropertyPanel(bool show) {
    m_settings.setValue(QStringLiteral("ui/showPropertyPanel"), show);
}

int AppConfig::deviceSidebarWidth() const {
    return std::clamp(m_settings.value(QStringLiteral("ui/deviceSidebarWidth"), 184).toInt(), 148, 260);
}

void AppConfig::setDeviceSidebarWidth(int width) {
    m_settings.setValue(QStringLiteral("ui/deviceSidebarWidth"), std::clamp(width, 148, 260));
}

int AppConfig::viewTreeWidth() const {
    return std::clamp(m_settings.value(QStringLiteral("ui/viewTreeWidth"), 244).toInt(), 180, 360);
}

void AppConfig::setViewTreeWidth(int width) {
    m_settings.setValue(QStringLiteral("ui/viewTreeWidth"), std::clamp(width, 180, 360));
}

int AppConfig::propertyPanelWidth() const {
    return std::clamp(m_settings.value(QStringLiteral("ui/propertyPanelWidth"), 288).toInt(), 230, 400);
}

void AppConfig::setPropertyPanelWidth(int width) {
    m_settings.setValue(QStringLiteral("ui/propertyPanelWidth"), std::clamp(width, 230, 400));
}

bool AppConfig::showCanvasRulers() const {
    return m_settings.value(QStringLiteral("ui/showCanvasRulers"), true).toBool();
}

void AppConfig::setShowCanvasRulers(bool show) {
    m_settings.setValue(QStringLiteral("ui/showCanvasRulers"), show);
}

QString AppConfig::updateFeedUrl() const {
    return m_settings.value(QStringLiteral("updates/feedUrl"), QString()).toString().trimmed();
}

void AppConfig::setUpdateFeedUrl(const QString& url) {
    m_settings.setValue(QStringLiteral("updates/feedUrl"), url.trimmed());
}

bool AppConfig::checkUpdatesOnStartup() const {
    return m_settings.value(QStringLiteral("updates/checkOnStartup"), true).toBool();
}

void AppConfig::setCheckUpdatesOnStartup(bool enabled) {
    m_settings.setValue(QStringLiteral("updates/checkOnStartup"), enabled);
}

} // namespace dl
