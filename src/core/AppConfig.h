#pragma once

#include <QSettings>
#include <QString>

namespace dl {

class AppConfig {
public:
    static AppConfig& instance();

    // Tool paths
    QString adbPath() const;
    void setAdbPath(const QString& path);

    QString hdcPath() const;
    void setHdcPath(const QString& path);

    QString iosDevicectlPath() const;
    void setIosDevicectlPath(const QString& path);

    QString scrcpyServerPath() const;
    void setScrcpyServerPath(const QString& path);

    // Video settings
    int videoMaxSize() const;
    void setVideoMaxSize(int maxSize);

    int videoBitRate() const;
    void setVideoBitRate(int bitRate);

    int videoMaxFps() const;
    void setVideoMaxFps(int maxFps);

    // First run & inspector preferences
    bool firstRunCheckCompleted() const;
    void setFirstRunCheckCompleted(bool completed);

    bool freezeOnInspect() const;
    void setFreezeOnInspect(bool freeze);

    // Session-only (NOT persisted to disk per spec)
    QString preferredEngine() const;
    void setPreferredEngine(const QString& engine);

    QString harmonyEngine() const;
    void setHarmonyEngine(const QString& engine);

    QString iosEngine() const;
    void setIosEngine(const QString& engine);

    bool iosSegmentedDragging() const;
    void setIosSegmentedDragging(bool enabled);

    bool clipboardAutoSync() const;
    void setClipboardAutoSync(bool enabled);

    // Appearance & layout
    QString themeMode() const;
    void setThemeMode(const QString& mode);

    QString layoutStyle() const;
    void setLayoutStyle(const QString& style);

    bool showDeviceSidebar() const;
    void setShowDeviceSidebar(bool show);

    bool showViewTree() const;
    void setShowViewTree(bool show);

    bool showPropertyPanel() const;
    void setShowPropertyPanel(bool show);

    int deviceSidebarWidth() const;
    void setDeviceSidebarWidth(int width);

    int viewTreeWidth() const;
    void setViewTreeWidth(int width);

    int propertyPanelWidth() const;
    void setPropertyPanelWidth(int width);

    bool showCanvasRulers() const;
    void setShowCanvasRulers(bool show);

    // Updates
    QString updateFeedUrl() const;
    void setUpdateFeedUrl(const QString& url);

    bool checkUpdatesOnStartup() const;
    void setCheckUpdatesOnStartup(bool enabled);

private:
    AppConfig();

    mutable QSettings m_settings;
    QString m_androidEngine = QStringLiteral("auto");
};

} // namespace dl
