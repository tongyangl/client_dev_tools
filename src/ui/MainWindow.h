#pragma once

#include "adb/AdbManager.h"
#include "adb/LogcatStreamer.h"
#include "core/DeviceInfo.h"
#include "core/EnvironmentChecker.h"
#include "hdc/HarmonyInspector.h"
#include "hdc/HdcManager.h"
#include "hdc/HdcMirrorSession.h"
#include "hdc/HilogStreamer.h"
#include "inspector/InspectorCoordinator.h"
#include "inspector/ViewTreeArena.h"
#include "ios/IosDeviceManager.h"
#include "ios/IosInspector.h"
#include "ios/IosMirrorSession.h"
#include "ios/IosSyslogStreamer.h"
#include "ios/IosTouchController.h"
#include "scrcpy/ScrcpySession.h"

#include <QMainWindow>
#include <QSplitter>

#include <memory>

class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace dl {

class BusyButton;
class DeviceSidebar;
class PropertyPanel;
class QuickToolsDrawer;
class ScreenCanvasWidget;
class ViewTreePanel;

class ResettableSplitter : public QSplitter {
    Q_OBJECT
public:
    explicit ResettableSplitter(Qt::Orientation orientation, QWidget* parent = nullptr);

signals:
    void handleDoubleClicked(int handleIndex);

protected:
    QSplitterHandle* createHandle() override;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const EnvironmentReport& initialReport, QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void setupUi();
    void setupShortcuts();
    void setupBackends();
    void refreshThemeIcons();

    void rebuildUnifiedDeviceList();
    void selectDeviceByUniqueKey(const QString& key);
    void startMirrorForActiveDevice();
    void stopAllMirrorSessions();
    void startLogStreamForActiveDevice();
    void stopAllLogStreams();

    void triggerGrabViewTree();
    void triggerRefreshPageStack();
    void triggerInstallPackageDialog();
    void installPackageFile(const QString& filePath);
    void triggerScreenshot();
    void triggerClearAppData();
    void triggerForceStopApp();

    void setCanvasMode(int modeIdx);
    void setPaneVisible(int paneIdx, bool visible);
    void updateMinimalModeState();
    void updateActivityPill();
    void updateMemoryAndFpsStats();
    bool isLocalTextInputFocused() const;

    EnvironmentReport m_envReport;
    bool m_chromeConfigured = false;

    // Platform backends
    AdbManager* m_adbManager = nullptr;
    ScrcpySession* m_scrcpySession = nullptr;
    InspectorCoordinator* m_androidInspector = nullptr;
    LogcatStreamer* m_logcatStreamer = nullptr;

    HdcManager* m_hdcManager = nullptr;
    HdcMirrorSession* m_hdcMirror = nullptr;
    HarmonyInspector* m_harmonyInspector = nullptr;
    HilogStreamer* m_hilogStreamer = nullptr;

    IosDeviceManager* m_iosManager = nullptr;
    IosMirrorSession* m_iosMirror = nullptr;
    IosTouchController* m_iosTouch = nullptr;
    IosInspector* m_iosInspector = nullptr;
    IosSyslogStreamer* m_iosSyslog = nullptr;

    // Unified device state
    QVector<DeviceInfo> m_allDevices;
    DeviceInfo m_activeDevice;
    std::shared_ptr<ViewTreeArena> m_currentArena;
    bool m_androidClipboardSyncEnabled = true;

    // Header & status UI
    QWidget* m_headerWidget = nullptr;
    QPushButton* m_toggleSidebarBtn = nullptr;
    BusyButton* m_grabTreeBtn = nullptr;
    QPushButton* m_modeInteractBtn = nullptr;
    QPushButton* m_modeInspectBtn = nullptr;
    QPushButton* m_modeMeasureBtn = nullptr;
    QLabel* m_activityPill = nullptr;

    // 4-pane horizontal splitter + vertical drawer splitter
    QSplitter* m_verticalSplitter = nullptr;
    ResettableSplitter* m_mainSplitter = nullptr;
    DeviceSidebar* m_deviceSidebar = nullptr;
    ViewTreePanel* m_viewTreePanel = nullptr;
    QWidget* m_centerStage = nullptr;
    PropertyPanel* m_propertyPanel = nullptr;
    QuickToolsDrawer* m_drawer = nullptr;

    // Center stage bars & minimal float dock
    QPushButton* m_toggleTreeBtn = nullptr;
    QPushButton* m_togglePropBtn = nullptr;
    QPushButton* m_edgeLeftBtn = nullptr;
    QPushButton* m_edgeRightBtn = nullptr;
    QLabel* m_coordReadout = nullptr;
    QPushButton* m_rulerToggleBtn = nullptr;
    QPushButton* m_freezeToggleBtn = nullptr;
    QPushButton* m_boundsToggleBtn = nullptr;
    ScreenCanvasWidget* m_canvas = nullptr;

    QWidget* m_bottomActionBar = nullptr;
    QWidget* m_clipboardBar = nullptr;
    QLineEdit* m_clipboardEdit = nullptr;
    QPushButton* m_clipAutoSyncBtn = nullptr;
    QWidget* m_minimalDock = nullptr;
    QVector<QPushButton*> m_actionBtns;
    QVector<QPushButton*> m_dockActionBtns;

    // Telemetry
    QTimer* m_statsTimer = nullptr;
    QTimer* m_fgPollTimer = nullptr;
    int m_frameCountInWindow = 0;
    int m_currentFps = 0;
    double m_currentMemoryMb = 0.0;
    QString m_statusMessage;
};

} // namespace dl
