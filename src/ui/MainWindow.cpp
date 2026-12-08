#include "ui/MainWindow.h"

#include "core/AppConfig.h"
#include "core/BuildConfig.h"
#include "ui/ActionFeedback.h"
#include "ui/DeviceSidebar.h"
#include "ui/EnvironmentCheckDialog.h"
#include "ui/IconFactory.h"
#include "ui/MacWindowChrome.h"
#include "ui/PropertyPanel.h"
#include "ui/QuickToolsDrawer.h"
#include "ui/ScreenCanvasWidget.h"
#include "ui/ThemeManager.h"
#include "ui/ViewContextMenu.h"
#include "ui/ViewTreePanel.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QStandardPaths>
#include <QTextEdit>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <mach/mach.h>

namespace dl {

namespace {

class ResettableSplitterHandle : public QSplitterHandle {
public:
    ResettableSplitterHandle(Qt::Orientation orientation, ResettableSplitter* parent)
        : QSplitterHandle(orientation, parent),
          m_owner(parent) {}

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && m_owner) {
            for (int i = 1; i < m_owner->count(); ++i) {
                if (m_owner->handle(i) == this) {
                    emit m_owner->handleDoubleClicked(i);
                    event->accept();
                    return;
                }
            }
        }
        QSplitterHandle::mouseDoubleClickEvent(event);
    }

private:
    ResettableSplitter* m_owner = nullptr;
};

double readProcessFootprintMb() {
    task_vm_info_data_t vmInfo{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&vmInfo), &count) == KERN_SUCCESS) {
        return static_cast<double>(vmInfo.phys_footprint) / (1024.0 * 1024.0);
    }
    return 0.0;
}

uint32_t mapQtKeyToUsbHidUsage(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Return:
    case Qt::Key_Enter:     return 0x28;
    case Qt::Key_Escape:    return 0x29;
    case Qt::Key_Backspace: return 0x2A;
    case Qt::Key_Tab:       return 0x2B;
    case Qt::Key_Right:     return 0x4F;
    case Qt::Key_Left:      return 0x50;
    case Qt::Key_Down:      return 0x51;
    case Qt::Key_Up:        return 0x52;
    default:                return 0;
    }
}

} // namespace

ResettableSplitter::ResettableSplitter(Qt::Orientation orientation, QWidget* parent)
    : QSplitter(orientation, parent) {}

QSplitterHandle* ResettableSplitter::createHandle() {
    return new ResettableSplitterHandle(orientation(), this);
}

MainWindow::MainWindow(const EnvironmentReport& initialReport, QWidget* parent)
    : QMainWindow(parent),
      m_envReport(initialReport) {
    setWindowTitle(QStringLiteral("DroidLens"));
    resize(1340, 820);
    setMinimumSize(1020, 660);
    setAcceptDrops(true);

    m_androidClipboardSyncEnabled = AppConfig::instance().clipboardAutoSync();

    setupUi();
    setupShortcuts();
    setupBackends();

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this](bool dark) {
        refreshThemeIcons();
        if (m_chromeConfigured) {
            configureMacWindowChrome(this, dark);
        }
    });
    refreshThemeIcons();

    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(1000);
    connect(m_statsTimer, &QTimer::timeout, this, &MainWindow::updateMemoryAndFpsStats);
    m_statsTimer->start();

    m_fgPollTimer = new QTimer(this);
    m_fgPollTimer->setInterval(2500);
    connect(m_fgPollTimer, &QTimer::timeout, this, [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android && m_activeDevice.isOnline()) {
            m_adbManager->queryForegroundActivity(m_activeDevice.serial,
                                                  [this](const QString& pkg, const QString& act) {
                                                      if (pkg.isEmpty()) return;
                                                      m_activeDevice.currentPackage = pkg;
                                                      m_activeDevice.currentActivity = act;
                                                      updateActivityPill();
                                                      m_adbManager->queryPid(m_activeDevice.serial, pkg,
                                                                             [this](const QString& pid) {
                                                                                 m_drawer->logcatPanel()->setCurrentAppPid(pid);
                                                                             });
                                                  });
        }
    });
    m_fgPollTimer->start();

    updateActivityPill();
    m_drawer->appendRunLog(QStringLiteral("DroidLens %1 已启动").arg(QString::fromLatin1(dl::build::version)));
}

MainWindow::~MainWindow() {
    stopAllMirrorSessions();
    stopAllLogStreams();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!m_chromeConfigured) {
        m_chromeConfigured = true;
        configureMacWindowChrome(this, ThemeManager::instance().isDark());
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_headerWidget && event->type() == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            QWidget* child = m_headerWidget->childAt(me->pos());
            if (!child || qobject_cast<QLabel*>(child)) {
                if (windowHandle()) {
                    windowHandle()->startSystemMove();
                    return true;
                }
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& u : event->mimeData()->urls()) {
            const QString p = u.toLocalFile().toLower();
            if (p.endsWith(QStringLiteral(".apk")) || p.endsWith(QStringLiteral(".hap")) ||
                p.endsWith(QStringLiteral(".hsp")) || p.endsWith(QStringLiteral(".ipa")) ||
                p.endsWith(QStringLiteral(".app"))) {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        const QString p = u.toLocalFile();
        if (!p.isEmpty()) {
            installPackageFile(p);
            event->acceptProposedAction();
            return;
        }
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    auto& cfg = AppConfig::instance();
    cfg.setShowDeviceSidebar(m_deviceSidebar->isVisible());
    cfg.setShowViewTree(m_viewTreePanel->isVisible());
    cfg.setShowPropertyPanel(m_propertyPanel->isVisible());
    const auto sizes = m_mainSplitter->sizes();
    if (sizes.size() == 4) {
        if (sizes[0] > 0) cfg.setDeviceSidebarWidth(sizes[0]);
        if (sizes[1] > 0) cfg.setViewTreeWidth(sizes[1]);
        if (sizes[3] > 0) cfg.setPropertyPanelWidth(sizes[3]);
    }
    stopAllMirrorSessions();
    stopAllLogStreams();
    QMainWindow::closeEvent(event);
}

bool MainWindow::isLocalTextInputFocused() const {
    QWidget* fw = QApplication::focusWidget();
    return qobject_cast<QLineEdit*>(fw) != nullptr ||
           qobject_cast<QTextEdit*>(fw) != nullptr ||
           qobject_cast<QPlainTextEdit*>(fw) != nullptr ||
           qobject_cast<QComboBox*>(fw) != nullptr;
}

void MainWindow::setupUi() {
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 44px #UnifiedHeader (3-column QGridLayout keeps center segment mathematically centered H & V)
    m_headerWidget = new QWidget(central);
    m_headerWidget->setObjectName(QStringLiteral("UnifiedHeader"));
    m_headerWidget->setFixedHeight(44);
    m_headerWidget->installEventFilter(this);

    auto* hl = new QGridLayout(m_headerWidget);
    hl->setContentsMargins(12, 0, 12, 0);
    hl->setHorizontalSpacing(8);
    hl->setVerticalSpacing(0);
    hl->setColumnStretch(0, 1);
    hl->setColumnStretch(1, 0);
    hl->setColumnStretch(2, 1);

    auto* leftCluster = new QWidget(m_headerWidget);
    auto* lcl = new QHBoxLayout(leftCluster);
    lcl->setContentsMargins(0, 0, 0, 0);
    lcl->setSpacing(8);

    m_toggleSidebarBtn = new QPushButton(leftCluster);
    m_toggleSidebarBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_toggleSidebarBtn->setCheckable(true);
    m_toggleSidebarBtn->setChecked(AppConfig::instance().showDeviceSidebar());
    m_toggleSidebarBtn->setFixedSize(30, 28);
    m_toggleSidebarBtn->setToolTip(QStringLiteral("切换设备侧栏 (Cmd+1)"));
    connect(m_toggleSidebarBtn, &QPushButton::clicked, this, [this](bool checked) {
        setPaneVisible(0, checked);
    });
    lcl->addWidget(m_toggleSidebarBtn);

    m_grabTreeBtn = new BusyButton(QStringLiteral("抓取树"), leftCluster);
    m_grabTreeBtn->setProperty("role", QStringLiteral("accentSoft"));
    m_grabTreeBtn->setFixedHeight(28);
    m_grabTreeBtn->setToolTip(QStringLiteral("抓取当前页面 View 层级树 (Cmd+R)"));
    connect(m_grabTreeBtn, &QPushButton::clicked, this, &MainWindow::triggerGrabViewTree);
    lcl->addWidget(m_grabTreeBtn);
    lcl->addStretch(1);
    hl->addWidget(leftCluster, 0, 0, Qt::AlignVCenter | Qt::AlignLeft);

    // Refined macOS Segmented Mode Switch: fixed 32px height = 3px pad + 26px buttons + 3px pad
    auto* modePill = new QWidget(m_headerWidget);
    modePill->setObjectName(QStringLiteral("ModeSegmentHost"));
    modePill->setFixedHeight(32);
    modePill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto* ml = new QHBoxLayout(modePill);
    ml->setContentsMargins(3, 3, 3, 3);
    ml->setSpacing(2);

    m_modeInteractBtn = new QPushButton(QStringLiteral("投屏"), modePill);
    m_modeInspectBtn = new QPushButton(QStringLiteral("选控件"), modePill);
    m_modeMeasureBtn = new QPushButton(QStringLiteral("测距"), modePill);
    for (auto* b : {m_modeInteractBtn, m_modeInspectBtn, m_modeMeasureBtn}) {
        b->setProperty("role", QStringLiteral("segBtn"));
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(26);
    }
    m_modeInteractBtn->setChecked(true);
    connect(m_modeInteractBtn, &QPushButton::clicked, this, [this]() { setCanvasMode(0); });
    connect(m_modeInspectBtn, &QPushButton::clicked, this, [this]() { setCanvasMode(1); });
    connect(m_modeMeasureBtn, &QPushButton::clicked, this, [this]() { setCanvasMode(2); });
    ml->addWidget(m_modeInteractBtn);
    ml->addWidget(m_modeInspectBtn);
    ml->addWidget(m_modeMeasureBtn);
    hl->addWidget(modePill, 0, 1, Qt::AlignCenter);

    // Compact self-sizing Activity Pill (right-aligned, never clipped!)
    m_activityPill = new QLabel(QStringLiteral("○ 未连接设备"), m_headerWidget);
    m_activityPill->setObjectName(QStringLiteral("ActivityPill"));
    m_activityPill->setFixedHeight(26);
    m_activityPill->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_activityPill->setAlignment(Qt::AlignCenter);
    hl->addWidget(m_activityPill, 0, 2, Qt::AlignVCenter | Qt::AlignRight);

    root->addWidget(m_headerWidget);

    // Vertical splitter: main 4-pane stage + FULL-WIDTH bottom QuickToolsDrawer
    m_verticalSplitter = new QSplitter(Qt::Vertical, central);
    m_verticalSplitter->setHandleWidth(2);
    m_verticalSplitter->setChildrenCollapsible(false);

    // 4-pane ResettableSplitter
    m_mainSplitter = new ResettableSplitter(Qt::Horizontal, m_verticalSplitter);
    m_mainSplitter->setHandleWidth(2);
    m_mainSplitter->setChildrenCollapsible(false);

    m_deviceSidebar = new DeviceSidebar(m_mainSplitter);
    m_deviceSidebar->setEnvironmentWarning(m_envReport.hasWarningsOrMissing());
    m_viewTreePanel = new ViewTreePanel(m_mainSplitter);

    // Center stage
    m_centerStage = new QWidget(m_mainSplitter);
    m_centerStage->setMinimumWidth(280);
    auto* centerRoot = new QVBoxLayout(m_centerStage);
    centerRoot->setContentsMargins(0, 0, 0, 0);
    centerRoot->setSpacing(0);

    // 34px SpatialContextBar
    auto* ctxBar = new QWidget(m_centerStage);
    ctxBar->setObjectName(QStringLiteral("SpatialContextBar"));
    ctxBar->setFixedHeight(34);
    auto* cxl = new QHBoxLayout(ctxBar);
    cxl->setContentsMargins(6, 0, 6, 0);
    cxl->setSpacing(6);

    m_toggleTreeBtn = new QPushButton(ctxBar);
    m_toggleTreeBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_toggleTreeBtn->setCheckable(true);
    m_toggleTreeBtn->setChecked(AppConfig::instance().showViewTree());
    m_toggleTreeBtn->setFixedSize(26, 26);
    m_toggleTreeBtn->setToolTip(QStringLiteral("显示/隐藏 View 树 (Cmd+2)"));
    connect(m_toggleTreeBtn, &QPushButton::clicked, this, [this](bool checked) { setPaneVisible(1, checked); });

    m_coordReadout = new QLabel(QStringLiteral("X:—  Y:—"), ctxBar);
    m_coordReadout->setProperty("muted", true);
    QFont mono(QStringLiteral("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(11);
    m_coordReadout->setFont(mono);

    m_rulerToggleBtn = new QPushButton(ctxBar);
    m_rulerToggleBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_rulerToggleBtn->setCheckable(true);
    m_rulerToggleBtn->setChecked(AppConfig::instance().showCanvasRulers());
    m_rulerToggleBtn->setFixedSize(26, 26);
    m_rulerToggleBtn->setToolTip(QStringLiteral("显示/隐藏 dp/vp/pt 标尺"));
    connect(m_rulerToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
        AppConfig::instance().setShowCanvasRulers(checked);
        m_canvas->setShowRulers(checked);
    });

    m_freezeToggleBtn = new QPushButton(ctxBar);
    m_freezeToggleBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_freezeToggleBtn->setCheckable(true);
    m_freezeToggleBtn->setFixedSize(26, 26);
    m_freezeToggleBtn->setToolTip(QStringLiteral("冻结/恢复画面"));
    connect(m_freezeToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
        m_canvas->setFrozen(checked);
    });

    m_boundsToggleBtn = new QPushButton(ctxBar);
    m_boundsToggleBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_boundsToggleBtn->setCheckable(true);
    m_boundsToggleBtn->setFixedSize(26, 26);
    m_boundsToggleBtn->setToolTip(QStringLiteral("显示双色全控件线框"));
    connect(m_boundsToggleBtn, &QPushButton::toggled, this, [this](bool checked) {
        m_canvas->setShowAllBounds(checked);
    });

    m_togglePropBtn = new QPushButton(ctxBar);
    m_togglePropBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_togglePropBtn->setCheckable(true);
    m_togglePropBtn->setChecked(AppConfig::instance().showPropertyPanel());
    m_togglePropBtn->setFixedSize(26, 26);
    m_togglePropBtn->setToolTip(QStringLiteral("显示/隐藏属性面板 (Cmd+3)"));
    connect(m_togglePropBtn, &QPushButton::clicked, this, [this](bool checked) { setPaneVisible(3, checked); });

    cxl->addWidget(m_toggleTreeBtn);
    cxl->addWidget(m_coordReadout);
    cxl->addStretch(1);
    cxl->addWidget(m_rulerToggleBtn);
    cxl->addWidget(m_freezeToggleBtn);
    cxl->addWidget(m_boundsToggleBtn);
    cxl->addWidget(m_togglePropBtn);
    centerRoot->addWidget(ctxBar);

    // Canvas row with left/right edge reveal buttons and minimal float dock
    auto* canvasRow = new QWidget(m_centerStage);
    auto* crl = new QHBoxLayout(canvasRow);
    crl->setContentsMargins(0, 0, 0, 0);
    crl->setSpacing(0);

    m_edgeLeftBtn = new QPushButton(canvasRow);
    m_edgeLeftBtn->setProperty("role", QStringLiteral("edgeReveal"));
    m_edgeLeftBtn->setFixedSize(14, 52);
    m_edgeLeftBtn->setToolTip(QStringLiteral("展开左侧面板"));
    connect(m_edgeLeftBtn, &QPushButton::clicked, this, [this]() {
        if (!m_viewTreePanel->isVisible()) setPaneVisible(1, true);
        else setPaneVisible(0, true);
    });

    m_canvas = new ScreenCanvasWidget(canvasRow);
    m_canvas->setShowRulers(AppConfig::instance().showCanvasRulers());

    // 40px #MinimalFloatDock (shown when all 3 side panes hidden)
    m_minimalDock = new QWidget(canvasRow);
    m_minimalDock->setObjectName(QStringLiteral("MinimalFloatDock"));
    m_minimalDock->setFixedWidth(40);
    m_minimalDock->setVisible(false);
    auto* mdl = new QVBoxLayout(m_minimalDock);
    mdl->setContentsMargins(5, 8, 5, 8);
    mdl->setSpacing(6);
    mdl->addStretch(1);
    struct MiniSpec { const char* tip; std::function<void()> fn; };
    const MiniSpec miniSpecs[] = {
        {"返回", [this]() {
            if (m_activeDevice.platform == DevicePlatform::Android) m_scrcpySession->sendBackOrScreenOn(0);
            else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) m_hdcMirror->enqueuePressBack();
            else if (m_activeDevice.isSimulator) m_iosMirror->sendSimulatorLeftEdgeBack();
        }},
        {"主页", [this]() {
            if (m_activeDevice.platform == DevicePlatform::Android) {
                m_scrcpySession->sendKeyEvent(0, 3); m_scrcpySession->sendKeyEvent(1, 3);
            } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) m_hdcMirror->enqueuePressHome();
            else if (m_activeDevice.isSimulator) m_iosMirror->sendSimulatorHardwareButton(0);
            else m_iosTouch->sendHomeButton();
        }},
        {"多任务", [this]() {
            if (m_activeDevice.platform == DevicePlatform::Android) {
                m_scrcpySession->sendKeyEvent(0, 187); m_scrcpySession->sendKeyEvent(1, 187);
            } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) m_hdcMirror->enqueuePressRecent();
        }},
        {"截屏", [this]() { triggerScreenshot(); }},
        {"抓取树", [this]() { triggerGrabViewTree(); }},
        {"清数据", [this]() { triggerClearAppData(); }},
        {"强杀", [this]() { triggerForceStopApp(); }},
        {"恢复面板", [this]() { setPaneVisible(0, true); setPaneVisible(1, true); setPaneVisible(3, true); }},
    };
    for (const auto& ms : miniSpecs) {
        auto* btn = new QPushButton(m_minimalDock);
        btn->setProperty("role", QStringLiteral("canvasIconBtn"));
        btn->setFixedSize(30, 30);
        btn->setToolTip(QString::fromUtf8(ms.tip));
        connect(btn, &QPushButton::clicked, this, ms.fn);
        mdl->addWidget(btn);
        m_actionBtns.push_back(btn);
    }
    mdl->addStretch(1);

    m_edgeRightBtn = new QPushButton(canvasRow);
    m_edgeRightBtn->setProperty("role", QStringLiteral("edgeReveal"));
    m_edgeRightBtn->setFixedSize(14, 52);
    m_edgeRightBtn->setToolTip(QStringLiteral("展开属性面板"));
    connect(m_edgeRightBtn, &QPushButton::clicked, this, [this]() { setPaneVisible(3, true); });

    crl->addWidget(m_edgeLeftBtn);
    crl->addWidget(m_canvas, 1);
    crl->addWidget(m_minimalDock);
    crl->addWidget(m_edgeRightBtn);
    centerRoot->addWidget(canvasRow, 1);

    // Centered floating rounded icon pill dock below canvas
    m_bottomActionBar = new QWidget(m_centerStage);
    m_bottomActionBar->setObjectName(QStringLiteral("CanvasActionBar"));
    m_bottomActionBar->setFixedHeight(44);
    auto* ablOuter = new QHBoxLayout(m_bottomActionBar);
    ablOuter->setContentsMargins(10, 4, 10, 4);
    ablOuter->addStretch(1);

    auto* dockPill = new QFrame(m_bottomActionBar);
    dockPill->setProperty("card", true);
    auto* abl = new QHBoxLayout(dockPill);
    abl->setContentsMargins(8, 3, 8, 3);
    abl->setSpacing(4);

    auto makeActionBtn = [&](const QString& tip, auto slot) {
        auto* b = new QPushButton(dockPill);
        b->setProperty("role", QStringLiteral("canvasIconBtn"));
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(30, 28);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, slot);
        abl->addWidget(b);
        m_dockActionBtns.push_back(b);
        return b;
    };

    makeActionBtn(QStringLiteral("返回键"), [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            if (!m_scrcpySession->sendBackOrScreenOn(0)) m_adbManager->sendKeyEvent(m_activeDevice.serial, 4);
            else m_scrcpySession->sendBackOrScreenOn(1);
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            if (!m_hdcMirror->enqueuePressBack()) m_hdcManager->shellKeyEvent(m_activeDevice.serial, QStringLiteral("Back"));
        } else if (m_activeDevice.isSimulator) {
            m_iosMirror->sendSimulatorLeftEdgeBack();
        }
    });
    makeActionBtn(QStringLiteral("主页 (Home)"), [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            if (!m_scrcpySession->sendKeyEvent(0, 3)) m_adbManager->sendKeyEvent(m_activeDevice.serial, 3);
            else m_scrcpySession->sendKeyEvent(1, 3);
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            if (!m_hdcMirror->enqueuePressHome()) m_hdcManager->shellKeyEvent(m_activeDevice.serial, QStringLiteral("Home"));
        } else if (m_activeDevice.isSimulator) {
            m_iosMirror->sendSimulatorHardwareButton(0);
        } else {
            m_iosTouch->sendHomeButton();
        }
    });
    makeActionBtn(QStringLiteral("最近任务"), [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            if (!m_scrcpySession->sendKeyEvent(0, 187)) m_adbManager->sendKeyEvent(m_activeDevice.serial, 187);
            else m_scrcpySession->sendKeyEvent(1, 187);
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcMirror->enqueuePressRecent();
        }
    });
    makeActionBtn(QStringLiteral("保存截屏到 Downloads"), [this]() { triggerScreenshot(); });
    makeActionBtn(QStringLiteral("安装应用 (Cmd+I)"), [this]() { triggerInstallPackageDialog(); });
    makeActionBtn(QStringLiteral("清除当前前台应用数据"), [this]() { triggerClearAppData(); });
    makeActionBtn(QStringLiteral("强杀当前前台应用"), [this]() { triggerForceStopApp(); });

    ablOuter->addWidget(dockPill);
    ablOuter->addStretch(1);
    centerRoot->addWidget(m_bottomActionBar);

    // Compact bidirectional clipboard bar (Android)
    m_clipboardBar = new QWidget(m_centerStage);
    m_clipboardBar->setObjectName(QStringLiteral("ClipboardBar"));
    m_clipboardBar->setFixedHeight(38);
    auto* cbl = new QHBoxLayout(m_clipboardBar);
    cbl->setContentsMargins(14, 0, 14, 6);
    cbl->setSpacing(6);

    m_clipboardEdit = new QLineEdit(m_clipboardBar);
    m_clipboardEdit->setPlaceholderText(QStringLiteral("输入文本并推送到设备剪贴板…"));
    auto* sendClipBtn = new QPushButton(QStringLiteral("推送并粘贴"), m_clipboardBar);
    sendClipBtn->setProperty("role", QStringLiteral("accentSoft"));
    connect(sendClipBtn, &QPushButton::clicked, this, [this]() {
        const QString txt = m_clipboardEdit->text();
        if (txt.isEmpty()) return;
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->setDeviceClipboard(txt, true);
            m_drawer->appendRunLog(QStringLiteral("已推送文本到 Android 剪贴板并粘贴"));
        } else if (m_activeDevice.platform == DevicePlatform::iOS && m_activeDevice.isSimulator) {
            m_iosManager->setSimulatorClipboard(m_activeDevice.iosUdid, txt, {});
        }
    });
    auto* pullClipBtn = new QPushButton(QStringLiteral("拉取"), m_clipboardBar);
    connect(pullClipBtn, &QPushButton::clicked, this, [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->requestClipboard(ScrcpyCopyKey::None);
        }
    });
    m_clipAutoSyncBtn = new QPushButton(QStringLiteral("自动同步"), m_clipboardBar);
    m_clipAutoSyncBtn->setProperty("role", QStringLiteral("miniSeg"));
    m_clipAutoSyncBtn->setCheckable(true);
    m_clipAutoSyncBtn->setChecked(m_androidClipboardSyncEnabled);
    connect(m_clipAutoSyncBtn, &QPushButton::toggled, this, [this](bool on) {
        m_androidClipboardSyncEnabled = on;
        AppConfig::instance().setClipboardAutoSync(on);
    });

    cbl->addWidget(m_clipboardEdit, 1);
    cbl->addWidget(sendClipBtn);
    cbl->addWidget(pullClipBtn);
    cbl->addWidget(m_clipAutoSyncBtn);
    centerRoot->addWidget(m_clipboardBar);

    m_propertyPanel = new PropertyPanel(m_mainSplitter);

    m_mainSplitter->addWidget(m_deviceSidebar);
    m_mainSplitter->addWidget(m_viewTreePanel);
    m_mainSplitter->addWidget(m_centerStage);
    m_mainSplitter->addWidget(m_propertyPanel);

    m_mainSplitter->setStretchFactor(0, 0);
    m_mainSplitter->setStretchFactor(1, 0);
    m_mainSplitter->setStretchFactor(2, 1);
    m_mainSplitter->setStretchFactor(3, 0);

    // Double-click splitter handle resets corresponding pane to 184 / 244 / 288 px
    connect(m_mainSplitter, &ResettableSplitter::handleDoubleClicked, this, [this](int handleIdx) {
        QList<int> sizes = m_mainSplitter->sizes();
        if (sizes.size() != 4) return;
        const int total = sizes[0] + sizes[1] + sizes[2] + sizes[3];
        if (handleIdx == 1) sizes[0] = 184;
        else if (handleIdx == 2) sizes[1] = 244;
        else if (handleIdx == 3) sizes[3] = 288;
        sizes[2] = std::max(280, total - sizes[0] - sizes[1] - sizes[3]);
        m_mainSplitter->setSizes(sizes);
    });

    m_drawer = new QuickToolsDrawer(m_verticalSplitter);
    m_verticalSplitter->addWidget(m_mainSplitter);
    m_verticalSplitter->addWidget(m_drawer);
    m_verticalSplitter->setStretchFactor(0, 1);
    m_verticalSplitter->setStretchFactor(1, 0);
    m_verticalSplitter->setSizes({740, QuickToolsDrawer::kCollapsedHeight});

    connect(m_drawer, &QuickToolsDrawer::drawerOpenChanged, this, [this](bool open, int tabIdx) {
        m_deviceSidebar->setActiveDrawerTab(tabIdx, open);
        const int totalH = std::max(400, m_verticalSplitter->height());
        if (open) {
            const int drawerH = std::clamp(totalH / 3, 210, 320);
            m_verticalSplitter->setSizes({totalH - drawerH, drawerH});
        } else {
            m_verticalSplitter->setSizes({totalH - QuickToolsDrawer::kCollapsedHeight,
                                          QuickToolsDrawer::kCollapsedHeight});
        }
    });

    root->addWidget(m_verticalSplitter, 1);
    setCentralWidget(central);

    // Restore persisted pane visibility & widths
    auto& cfg = AppConfig::instance();
    m_deviceSidebar->setVisible(cfg.showDeviceSidebar());
    m_viewTreePanel->setVisible(cfg.showViewTree());
    m_propertyPanel->setVisible(cfg.showPropertyPanel());
    m_mainSplitter->setSizes({
        cfg.showDeviceSidebar() ? cfg.deviceSidebarWidth() : 0,
        cfg.showViewTree() ? cfg.viewTreeWidth() : 0,
        620,
        cfg.showPropertyPanel() ? cfg.propertyPanelWidth() : 0,
    });
    updateMinimalModeState();

    // Wire UI internal signals
    connect(m_deviceSidebar, &DeviceSidebar::deviceSelected, this, &MainWindow::selectDeviceByUniqueKey);
    connect(m_deviceSidebar, &DeviceSidebar::drawerTabRequested, m_drawer, &QuickToolsDrawer::openTab);
    connect(m_deviceSidebar, &DeviceSidebar::themeCycleRequested, &ThemeManager::instance(), &ThemeManager::cycleMode);
    connect(m_deviceSidebar, &DeviceSidebar::envCheckRequested, this, [this]() {
        EnvironmentCheckDialog dlg(EnvironmentChecker::runCheck(), this);
        if (dlg.exec() == QDialog::Accepted) {
            m_envReport = dlg.latestReport();
            m_deviceSidebar->setEnvironmentWarning(m_envReport.hasWarningsOrMissing());
            m_adbManager->setAdbPath(m_envReport.adbPath);
            m_scrcpySession->setTools(m_envReport.adbPath, m_envReport.scrcpyServerPath, m_envReport.scrcpyVersion);
            m_hdcManager->setHdcPath(m_envReport.hdcPath);
            m_hdcMirror->setHdcPath(m_envReport.hdcPath);
            m_iosManager->setTools(m_envReport.iosDevicectlPath, m_envReport.iosSimctlPath);
            m_iosMirror->setSimctlPath(m_envReport.iosSimctlPath);
            m_iosSyslog->setTools(m_envReport.iosSimctlPath, m_envReport.iosSyslogPath);
        }
    });
    connect(m_deviceSidebar, &DeviceSidebar::engineChanged, this, [this](const QString& engineId) {
        switch (m_activeDevice.platform) {
        case DevicePlatform::Android:     AppConfig::instance().setPreferredEngine(engineId); break;
        case DevicePlatform::HarmonyNext: AppConfig::instance().setHarmonyEngine(engineId); break;
        case DevicePlatform::iOS:         AppConfig::instance().setIosEngine(engineId); break;
        }
    });

    connect(m_viewTreePanel, &ViewTreePanel::hidePanelRequested, this, [this]() { setPaneVisible(1, false); });
    connect(m_propertyPanel, &PropertyPanel::hidePanelRequested, this, [this]() { setPaneVisible(3, false); });
    connect(m_propertyPanel, &PropertyPanel::statusFeedback, m_drawer, &QuickToolsDrawer::appendRunLog);
    connect(m_drawer->logcatPanel(), &LogcatPanel::statusFeedback, m_drawer, &QuickToolsDrawer::appendRunLog);

    connect(m_canvas, &ScreenCanvasWidget::cursorDevicePosChanged, this, [this](const QPoint& dp, bool inside) {
        if (!inside) {
            m_coordReadout->setText(QStringLiteral("X:—  Y:—"));
        } else {
            const auto& m = m_canvas->mapper();
            const QString u = m_activeDevice.capabilities().densityUnit;
            m_coordReadout->setText(QStringLiteral("X:%1(%2%5)  Y:%3(%4%5)")
                                        .arg(dp.x()).arg(m.pxToDpRounded(dp.x()))
                                        .arg(dp.y()).arg(m.pxToDpRounded(dp.y())).arg(u));
        }
    });
    connect(m_canvas, &ScreenCanvasWidget::pixelSampled, m_propertyPanel, &PropertyPanel::setPixelSample);
    connect(m_canvas, &ScreenCanvasWidget::nodeSelected, this, [this](uint32_t nodeId, int idx, int count) {
        m_viewTreePanel->selectNode(nodeId);
        m_viewTreePanel->setOverlapHint(idx, count);
        m_propertyPanel->setSelectedNode(nodeId);
    });
    connect(m_viewTreePanel, &ViewTreePanel::nodeSelected, this, [this](uint32_t nodeId) {
        m_canvas->setSelectedNode(nodeId);
        m_propertyPanel->setSelectedNode(nodeId);
    });

    auto openNodeMenu = [this](uint32_t nodeId, const QPoint& globalPos) {
        if (!m_currentArena) return;
        ViewContextMenuCallbacks cb;
        cb.selectNode = [this](uint32_t id) {
            m_canvas->setSelectedNode(id);
            m_viewTreePanel->selectNode(id);
            m_propertyPanel->setSelectedNode(id);
        };
        cb.filterByClass = [this](const QString& cls) {
            setPaneVisible(1, true);
            m_viewTreePanel->setFilterKeyword(cls);
        };
        cb.startMeasureFromNode = [this](uint32_t id) {
            m_canvas->setSelectedNode(id);
            setCanvasMode(2);
        };
        cb.tapDeviceCenter = [this](const QPoint& pt) {
            if (m_activeDevice.platform == DevicePlatform::Android) {
                m_adbManager->sendTap(m_activeDevice.serial, pt.x(), pt.y());
            } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
                if (!m_hdcMirror->enqueueClick(pt.x(), pt.y())) {
                    m_hdcManager->shellClick(m_activeDevice.serial, pt.x(), pt.y());
                }
            }
        };
        cb.cropScreenshot = [this](uint32_t id, bool saveToDisk) {
            const QImage cropped = m_canvas->cropNodeImage(id);
            if (cropped.isNull()) return;
            if (!saveToDisk) {
                QApplication::clipboard()->setImage(cropped);
                m_drawer->appendRunLog(QStringLiteral("已截取控件图像到剪贴板"));
            } else {
                const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
                const QString path = dir + QStringLiteral("/droidlens_view_%1.png")
                                               .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
                if (cropped.save(path, "PNG")) {
                    m_drawer->appendRunLog(QStringLiteral("已保存控件截图至 ") + path);
                }
            }
        };
        cb.quickToggleHidden = [this](uint32_t id, bool hide) {
            if (!m_currentArena) return;
            const UiNode* n = m_currentArena->node(id);
            if (!n) return;
            if (m_activeDevice.platform == DevicePlatform::Android) {
                m_androidInspector->applyRuntimeEdits(
                    m_activeDevice.serial, m_currentArena->packageName(), n->memAddr,
                    {{QStringLiteral("VF"), hide ? QStringLiteral("8") : QStringLiteral("0")}},
                    [this](bool ok, const QString& detail) {
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                    });
            } else if (m_activeDevice.platform == DevicePlatform::iOS) {
                const uint64_t oid = n->lookinViewOid ? n->lookinViewOid : n->lookinLayerOid;
                m_iosInspector->applyRuntimeEdits(
                    m_activeDevice.iosUdid, m_activeDevice.isSimulator, AppConfig::instance().iosEngine(),
                    {{oid, QStringLiteral("setHidden:"), hide ? QStringLiteral("true") : QStringLiteral("false")}},
                    [this](bool ok, const QString& detail) {
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                    });
            }
        };
        cb.quickSetAlpha = [this](uint32_t id, float alpha) {
            if (!m_currentArena) return;
            const UiNode* n = m_currentArena->node(id);
            if (!n) return;
            if (m_activeDevice.platform == DevicePlatform::Android) {
                m_androidInspector->applyRuntimeEdits(
                    m_activeDevice.serial, m_currentArena->packageName(), n->memAddr,
                    {{QStringLiteral("A"), QString::number(alpha, 'f', 2)}},
                    [this](bool ok, const QString& detail) {
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                    });
            } else if (m_activeDevice.platform == DevicePlatform::iOS) {
                const uint64_t oid = n->lookinViewOid ? n->lookinViewOid : n->lookinLayerOid;
                m_iosInspector->applyRuntimeEdits(
                    m_activeDevice.iosUdid, m_activeDevice.isSimulator, AppConfig::instance().iosEngine(),
                    {{oid, QStringLiteral("setOpacity:"), QString::number(alpha, 'f', 2)}},
                    [this](bool ok, const QString& detail) {
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                    });
            }
        };
        cb.showStatus = [this](const QString& msg) { m_drawer->appendRunLog(msg); };
        ViewContextMenu::exec(this, globalPos, m_activeDevice, *m_currentArena, nodeId, cb);
    };
    connect(m_canvas, &ScreenCanvasWidget::nodeContextMenuRequested, this, openNodeMenu);
    connect(m_viewTreePanel, &ViewTreePanel::nodeContextMenuRequested, this, openNodeMenu);
    connect(m_canvas, &ScreenCanvasWidget::packageFileDropped, this, &MainWindow::installPackageFile);
}

void MainWindow::setupShortcuts() {
    auto addSc = [this](const QKeySequence& seq, std::function<void()> fn, bool skipWhenTextFocused = false) {
        auto* sc = new QShortcut(seq, this);
        connect(sc, &QShortcut::activated, this, [this, fn = std::move(fn), skipWhenTextFocused]() {
            if (skipWhenTextFocused && isLocalTextInputFocused()) return;
            fn();
        });
    };

    addSc(QKeySequence(Qt::Key_1), [this]() { setCanvasMode(0); }, true);
    addSc(QKeySequence(Qt::Key_2), [this]() { setCanvasMode(1); }, true);
    addSc(QKeySequence(Qt::Key_3), [this]() { setCanvasMode(2); }, true);
    addSc(QKeySequence(QStringLiteral("Ctrl+R")), [this]() { triggerGrabViewTree(); });
    addSc(QKeySequence(QStringLiteral("Ctrl+1")), [this]() { setPaneVisible(0, m_deviceSidebar->isHidden()); });
    addSc(QKeySequence(QStringLiteral("Ctrl+2")), [this]() { setPaneVisible(1, m_viewTreePanel->isHidden()); });
    addSc(QKeySequence(QStringLiteral("Ctrl+3")), [this]() { setPaneVisible(3, m_propertyPanel->isHidden()); });
    addSc(QKeySequence(QStringLiteral("Ctrl+I")), [this]() { triggerInstallPackageDialog(); });
    addSc(QKeySequence(QStringLiteral("Ctrl+L")), [this]() { m_drawer->openTab(0); });
    addSc(QKeySequence(QStringLiteral("Ctrl+Shift+S")), [this]() {
        m_drawer->openTab(1);
        triggerRefreshPageStack();
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Shift+E")), [this]() {
        emit m_deviceSidebar->envCheckRequested();
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Shift+V")), [this]() {
        const QString text = QApplication::clipboard()->text();
        if (!text.isEmpty() && m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->setDeviceClipboard(text, true);
        }
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+Shift+C")), [this]() {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->requestClipboard(ScrcpyCopyKey::Copy);
        }
    });
    addSc(QKeySequence(QStringLiteral("Ctrl+V")), [this]() {
        if (m_canvas->mode() == CanvasMode::Interact && m_activeDevice.platform == DevicePlatform::Android) {
            const QString text = QApplication::clipboard()->text();
            if (!text.isEmpty()) m_scrcpySession->setDeviceClipboard(text, true);
        }
    }, true);
    addSc(QKeySequence(QStringLiteral("Ctrl+C")), [this]() {
        if (m_canvas->mode() == CanvasMode::Interact && m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->requestClipboard(ScrcpyCopyKey::Copy);
        } else if (m_currentArena && m_canvas->selectedNode() != kInvalidNode) {
            if (const UiNode* n = m_currentArena->node(m_canvas->selectedNode())) {
                QApplication::clipboard()->setText(!n->resourceId.isEmpty() ? n->resourceId : n->className);
            }
        }
    }, true);
}

void MainWindow::setupBackends() {
    // Android
    m_adbManager = new AdbManager(this);
    m_adbManager->setAdbPath(m_envReport.adbPath);
    m_scrcpySession = new ScrcpySession(this);
    m_scrcpySession->setTools(m_envReport.adbPath, m_envReport.scrcpyServerPath, m_envReport.scrcpyVersion);
    m_scrcpySession->setVideoConfig(AppConfig::instance().videoMaxSize(),
                                    AppConfig::instance().videoBitRate(),
                                    AppConfig::instance().videoMaxFps());
    m_androidInspector = new InspectorCoordinator(m_adbManager, this);
    m_logcatStreamer = new LogcatStreamer(this);
    m_logcatStreamer->setAdbPath(m_envReport.adbPath);

    // HarmonyOS NEXT
    m_hdcManager = new HdcManager(this);
    m_hdcManager->setHdcPath(m_envReport.hdcPath);
    m_hdcMirror = new HdcMirrorSession(this);
    m_hdcMirror->setHdcPath(m_envReport.hdcPath);
    m_harmonyInspector = new HarmonyInspector(m_hdcManager, this);
    m_hilogStreamer = new HilogStreamer(this);
    m_hilogStreamer->setHdcPath(m_envReport.hdcPath);

    // iOS
    m_iosManager = new IosDeviceManager(this);
    m_iosManager->setTools(m_envReport.iosDevicectlPath, m_envReport.iosSimctlPath);
    m_iosMirror = new IosMirrorSession(this);
    m_iosMirror->setSimctlPath(m_envReport.iosSimctlPath);
    m_iosTouch = new IosTouchController(this);
    m_iosTouch->setSegmentedDragging(AppConfig::instance().iosSegmentedDragging());
    m_iosInspector = new IosInspector(this);
    m_iosSyslog = new IosSyslogStreamer(this);
    m_iosSyslog->setTools(m_envReport.iosSimctlPath, m_envReport.iosSyslogPath);

    // Device list fusion
    connect(m_adbManager, &AdbManager::devicesChanged, this, &MainWindow::rebuildUnifiedDeviceList);
    connect(m_hdcManager, &HdcManager::devicesChanged, this, &MainWindow::rebuildUnifiedDeviceList);
    connect(m_iosManager, &IosDeviceManager::devicesChanged, this, &MainWindow::rebuildUnifiedDeviceList);
    connect(m_adbManager, &AdbManager::logMessage, m_drawer, &QuickToolsDrawer::appendRunLog);

    // Video frame signals
    connect(m_scrcpySession, &ScrcpySession::frameReady, this, [this]() {
        if (m_activeDevice.platform != DevicePlatform::Android) return;
        ++m_frameCountInWindow;
        m_canvas->updateFrameFromBuffer(m_scrcpySession->frameBuffer());
    }, Qt::QueuedConnection);
    connect(m_scrcpySession, &ScrcpySession::videoSizeChanged, this, [this](const QSize& s) {
        if (m_activeDevice.platform == DevicePlatform::Android) m_canvas->setVideoSize(s);
    }, Qt::QueuedConnection);
    connect(m_scrcpySession, &ScrcpySession::deviceClipboardChanged, this, [this](const QString& txt) {
        m_clipboardEdit->setText(txt);
        if (m_androidClipboardSyncEnabled) {
            QApplication::clipboard()->setText(txt);
        }
    }, Qt::QueuedConnection);
    connect(m_scrcpySession, &ScrcpySession::sessionError, this, [this](const QString& err) {
        m_drawer->appendRunLog(QStringLiteral("[scrcpy] ") + err);
        m_canvas->clearFrame(err);
    }, Qt::QueuedConnection);

    connect(m_hdcMirror, &HdcMirrorSession::frameReady, this, [this]() {
        if (m_activeDevice.platform != DevicePlatform::HarmonyNext) return;
        ++m_frameCountInWindow;
        m_canvas->updateFrameFromBuffer(m_hdcMirror->frameBuffer());
    }, Qt::QueuedConnection);
    connect(m_hdcMirror, &HdcMirrorSession::displayMetricsDetected, this, [this](const QSize& sz, int dpi) {
        if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcManager->updateDeviceDisplayMetrics(m_activeDevice.serial, sz, dpi);
            if (!sz.isEmpty()) m_activeDevice.screenSize = sz;
            if (dpi > 0) m_activeDevice.densityDpi = dpi;
            m_canvas->setDeviceInfo(m_activeDevice.screenSize, m_activeDevice.densityDpi, QStringLiteral("vp"));
            m_deviceSidebar->setActiveDevice(m_activeDevice);
        }
    }, Qt::QueuedConnection);
    connect(m_hdcMirror, &HdcMirrorSession::sessionError, this, [this](const QString& err) {
        m_drawer->appendRunLog(QStringLiteral("[HDC 投屏] ") + err);
    }, Qt::QueuedConnection);

    connect(m_iosMirror, &IosMirrorSession::frameReady, this, [this]() {
        if (m_activeDevice.platform != DevicePlatform::iOS) return;
        ++m_frameCountInWindow;
        m_canvas->updateFrameFromBuffer(m_iosMirror->frameBuffer());
    }, Qt::QueuedConnection);
    connect(m_iosMirror, &IosMirrorSession::devicePixelSizeDetected, this, [this](const QSize& px) {
        if (m_activeDevice.platform == DevicePlatform::iOS) {
            m_activeDevice.screenSize = px;
            m_iosManager->updateRuntimeDisplayMetrics(m_activeDevice.serial, px, m_activeDevice.densityDpi);
            m_canvas->setDeviceInfo(px, m_activeDevice.densityDpi, QStringLiteral("pt"));
            m_deviceSidebar->setActiveDevice(m_activeDevice);
        }
    }, Qt::QueuedConnection);
    connect(m_iosMirror, &IosMirrorSession::videoSizeChanged, this, [this](const QSize& sz) {
        if (m_activeDevice.platform == DevicePlatform::iOS) {
            m_canvas->setVideoSize(sz);
            m_iosTouch->setVideoPixelSize(sz);
        }
    }, Qt::QueuedConnection);
    connect(m_iosMirror, &IosMirrorSession::sessionError, this, [this](const QString& err) {
        m_drawer->appendRunLog(QStringLiteral("[iOS 投屏] ") + err);
        m_canvas->clearFrame(err);
    }, Qt::QueuedConnection);
    connect(m_iosTouch, &IosTouchController::touchError, this, [this](const QString& err) {
        m_drawer->appendRunLog(QStringLiteral("[WDA] ") + err);
    });

    // Canvas input forwarding -> active platform
    connect(m_canvas, &ScreenCanvasWidget::pointerPressed, this, [this](const QPoint& vp, const QSize& vs) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->sendTouchEvent(static_cast<uint8_t>(AndroidMotionAction::Down),
                                            vp.x(), vp.y(), static_cast<uint16_t>(vs.width()),
                                            static_cast<uint16_t>(vs.height()));
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            const QPoint dp = m_canvas->mapper().widgetToDevice(m_canvas->mapFromGlobal(QCursor::pos()));
            if (!m_hdcMirror->enqueueTouchDown(dp.x() >= 0 ? dp.x() : vp.x(), dp.y() >= 0 ? dp.y() : vp.y())) {
                m_hdcManager->shellClick(m_activeDevice.serial, vp.x(), vp.y());
            }
        } else if (m_activeDevice.platform == DevicePlatform::iOS) {
            if (m_activeDevice.isSimulator) {
                m_iosMirror->sendSimulatorTouchRatio(static_cast<double>(vp.x()) / std::max(1, vs.width()),
                                                     static_cast<double>(vp.y()) / std::max(1, vs.height()), true);
            } else {
                m_iosTouch->setVideoPixelSize(vs);
                m_iosTouch->handlePointerDown(vp);
            }
        }
    });
    connect(m_canvas, &ScreenCanvasWidget::pointerMoved, this, [this](const QPoint& vp, const QSize& vs) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->sendTouchEvent(static_cast<uint8_t>(AndroidMotionAction::Move),
                                            vp.x(), vp.y(), static_cast<uint16_t>(vs.width()),
                                            static_cast<uint16_t>(vs.height()));
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcMirror->enqueueTouchMove(vp.x(), vp.y());
        } else if (m_activeDevice.platform == DevicePlatform::iOS) {
            if (m_activeDevice.isSimulator) {
                m_iosMirror->sendSimulatorTouchRatio(static_cast<double>(vp.x()) / std::max(1, vs.width()),
                                                     static_cast<double>(vp.y()) / std::max(1, vs.height()), true);
            } else {
                m_iosTouch->handlePointerMove(vp);
            }
        }
    });
    connect(m_canvas, &ScreenCanvasWidget::pointerReleased, this, [this](const QPoint& vp, const QSize& vs) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->sendTouchEvent(static_cast<uint8_t>(AndroidMotionAction::Up),
                                            vp.x(), vp.y(), static_cast<uint16_t>(vs.width()),
                                            static_cast<uint16_t>(vs.height()));
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcMirror->enqueueTouchUp(vp.x(), vp.y());
        } else if (m_activeDevice.platform == DevicePlatform::iOS) {
            if (m_activeDevice.isSimulator) {
                m_iosMirror->sendSimulatorTouchRatio(static_cast<double>(vp.x()) / std::max(1, vs.width()),
                                                     static_cast<double>(vp.y()) / std::max(1, vs.height()), false);
            } else {
                m_iosTouch->handlePointerUp(vp);
            }
        }
    });
    connect(m_canvas, &ScreenCanvasWidget::pointerCancelled, m_iosTouch, &IosTouchController::handlePointerCancel);
    connect(m_canvas, &ScreenCanvasWidget::wheelScrolled, this,
            [this](const QPoint& vp, const QSize& vs, double h, double v) {
                if (m_activeDevice.platform == DevicePlatform::Android) {
                    m_scrcpySession->sendScrollEvent(vp.x(), vp.y(), static_cast<uint16_t>(vs.width()),
                                                     static_cast<uint16_t>(vs.height()), h, v);
                } else if (m_activeDevice.platform == DevicePlatform::iOS && !m_activeDevice.isSimulator) {
                    m_iosTouch->setVideoPixelSize(vs);
                    m_iosTouch->handleWheel(vp, h, v);
                }
            });
    connect(m_canvas, &ScreenCanvasWidget::keyPressed, this, [this](int androidKey, int qtKey) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->sendKeyEvent(0, androidKey);
            m_scrcpySession->sendKeyEvent(1, androidKey);
        } else if (m_activeDevice.platform == DevicePlatform::iOS && m_activeDevice.isSimulator) {
            const uint32_t usage = mapQtKeyToUsbHidUsage(qtKey);
            if (usage != 0) m_iosMirror->sendSimulatorKeyUsage(usage);
        }
    });
    connect(m_canvas, &ScreenCanvasWidget::textCommitted, this, [this](const QString& txt) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_scrcpySession->sendInjectText(txt);
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcManager->shellInputText(m_activeDevice.serial, txt);
        } else if (m_activeDevice.platform == DevicePlatform::iOS && !m_activeDevice.isSimulator) {
            m_iosTouch->sendText(txt);
        }
    });

    // Inspectors
    auto onTreeReady = [this](std::shared_ptr<ViewTreeArena> arena) {
        m_grabTreeBtn->setBusy(false);
        m_currentArena = std::move(arena);
        m_canvas->setViewTree(m_currentArena);
        m_viewTreePanel->setArena(m_currentArena);
        m_propertyPanel->setArena(m_currentArena);
        if (m_currentArena) {
            m_drawer->appendRunLog(QStringLiteral("抓树成功（%1 · %2 个节点）")
                                       .arg(m_currentArena->sourceEngine())
                                       .arg(m_currentArena->nodeCount()));
            if (m_canvas->mode() == CanvasMode::Interact) {
                setCanvasMode(1);
            }
        }
    };
    auto onGrabFailed = [this](const QString& err) {
        m_grabTreeBtn->setBusy(false);
        m_currentArena.reset();
        m_canvas->setViewTree({});
        m_viewTreePanel->setArena({});
        m_propertyPanel->setArena({});
        m_drawer->appendRunLog(QStringLiteral("[抓树失败] ") + err);
        showActionError(this, QStringLiteral("抓取 View 树失败"), err);
    };
    auto onFallback = [this](const QString& from, const QString& to, const QString& reason) {
        const QString msg = QStringLiteral("%1 失败（%2），已自动降级为 %3").arg(from, reason, to);
        m_propertyPanel->setEngineFallbackNotice(msg);
        m_drawer->appendRunLog(QStringLiteral("[引擎降级] ") + msg);
    };

    connect(m_androidInspector, &InspectorCoordinator::viewTreeReady, this, onTreeReady);
    connect(m_androidInspector, &InspectorCoordinator::grabFailed, this, onGrabFailed);
    connect(m_androidInspector, &InspectorCoordinator::engineFallback, this, onFallback);

    connect(m_harmonyInspector, &HarmonyInspector::viewTreeReady, this, onTreeReady);
    connect(m_harmonyInspector, &HarmonyInspector::grabFailed, this, onGrabFailed);
    connect(m_harmonyInspector, &HarmonyInspector::engineFallback, this, onFallback);

    connect(m_iosInspector, &IosInspector::viewTreeReady, this,
            [this, onTreeReady](std::shared_ptr<ViewTreeArena> arena, const QString& bundleId,
                                const QSize& pxSize, int dpi) {
                if (!bundleId.isEmpty() || !pxSize.isEmpty()) {
                    m_iosManager->updateRuntimeDisplayMetrics(m_activeDevice.serial, pxSize, dpi);
                    m_iosManager->updateRuntimeForeground(m_activeDevice.serial, bundleId,
                                                          arena ? arena->activityName() : QString());
                    if (!bundleId.isEmpty()) m_activeDevice.currentPackage = bundleId;
                    if (arena && !arena->activityName().isEmpty()) m_activeDevice.currentActivity = arena->activityName();
                    if (!pxSize.isEmpty()) m_activeDevice.screenSize = pxSize;
                    if (dpi > 0) m_activeDevice.densityDpi = dpi;
                    m_canvas->setDeviceInfo(m_activeDevice.screenSize, m_activeDevice.densityDpi, QStringLiteral("pt"));
                    updateActivityPill();
                }
                onTreeReady(std::move(arena));
            });
    connect(m_iosInspector, &IosInspector::grabFailed, this, onGrabFailed);

    // Runtime editing
    auto* rt = m_propertyPanel->runtimeEditPanel();
    connect(rt, &RuntimeEditPanel::validationError, this, [this](const QString& msg) {
        showActionError(this, QStringLiteral("属性格式无效"), msg);
    });
    connect(rt, &RuntimeEditPanel::androidEditsSubmitted, this,
            [this, rt](const QString& memAddr, const QVector<RuntimeEditOp>& ops) {
                rt->setSubmitting(true);
                m_androidInspector->applyRuntimeEdits(
                    m_activeDevice.serial, m_currentArena ? m_currentArena->packageName() : m_activeDevice.currentPackage,
                    memAddr, ops, [this, rt](bool ok, const QString& detail) {
                        rt->setSubmitting(false);
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                        else showActionError(this, QStringLiteral("运行时修改失败"), detail);
                    });
            });
    connect(rt, &RuntimeEditPanel::iosEditsSubmitted, this,
            [this, rt](const QVector<LookinAttrEdit>& edits) {
                rt->setSubmitting(true);
                m_iosInspector->applyRuntimeEdits(
                    m_activeDevice.iosUdid, m_activeDevice.isSimulator, AppConfig::instance().iosEngine(),
                    edits, [this, rt](bool ok, const QString& detail) {
                        rt->setSubmitting(false);
                        m_drawer->appendRunLog(detail);
                        if (ok) triggerGrabViewTree();
                        else showActionError(this, QStringLiteral("Lookin 运行时修改失败"), detail);
                    });
            });

    // Log streams
    connect(m_logcatStreamer, &LogcatStreamer::entriesBatchReady, m_drawer->logcatPanel(), &LogcatPanel::appendEntries);
    connect(m_hilogStreamer, &HilogStreamer::entriesBatchReady, m_drawer->logcatPanel(), &LogcatPanel::appendEntries);
    connect(m_iosSyslog, &IosSyslogStreamer::entriesBatchReady, m_drawer->logcatPanel(), &LogcatPanel::appendEntries);

    connect(m_drawer->logcatPanel(), &LogcatPanel::startRequested, this, &MainWindow::startLogStreamForActiveDevice);
    connect(m_drawer->logcatPanel(), &LogcatPanel::stopRequested, this, &MainWindow::stopAllLogStreams);

    // PageStack & QuickToolsDrawer switches
    connect(m_drawer->pageStackPanel(), &PageStackPanel::refreshRequested, this, &MainWindow::triggerRefreshPageStack);
    connect(m_drawer->pageStackPanel(), &PageStackPanel::launchComponentRequested, this,
            [this](const QString& pkg, const QString& comp) {
                if (m_activeDevice.platform == DevicePlatform::Android) {
                    m_adbManager->startActivity(m_activeDevice.serial, comp, [this](bool ok, const QString& d) {
                        m_drawer->appendRunLog((ok ? QStringLiteral("[拉起成功] ") : QStringLiteral("[拉起失败] ")) + d);
                    });
                } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
                    const QString ab = comp.section(QLatin1Char('/'), -1);
                    m_hdcManager->startAbility(m_activeDevice.serial, pkg, ab, [this](bool ok, const QString& d) {
                        m_drawer->appendRunLog((ok ? QStringLiteral("[拉起成功] ") : QStringLiteral("[拉起失败] ")) + d);
                    });
                }
            });

    connect(m_drawer, &QuickToolsDrawer::layoutBoundsToggled, this, [this](bool enabled) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_adbManager->setLayoutBounds(m_activeDevice.serial, enabled, [this, enabled](bool ok, const QString& d) {
                m_drawer->finishLayoutBoundsToggle(ok, enabled);
                m_drawer->appendRunLog(d);
            });
        } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
            m_hdcManager->setLayoutBounds(m_activeDevice.serial, enabled, [this, enabled](bool ok, const QString& d) {
                m_drawer->finishLayoutBoundsToggle(ok, enabled);
                m_drawer->appendRunLog(d);
            });
        } else {
            m_drawer->finishLayoutBoundsToggle(false, enabled);
        }
    });
    connect(m_drawer, &QuickToolsDrawer::gpuOverdrawToggled, this, [this](bool enabled) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_adbManager->setGpuOverdraw(m_activeDevice.serial, enabled, [this, enabled](bool ok, const QString& d) {
                m_drawer->finishGpuOverdrawToggle(ok, enabled);
                m_drawer->appendRunLog(d);
            });
        } else {
            m_drawer->finishGpuOverdrawToggle(false, enabled);
        }
    });
    connect(m_drawer, &QuickToolsDrawer::animScaleChanged, this, [this](double scale) {
        if (m_activeDevice.platform == DevicePlatform::Android) {
            m_adbManager->setAnimationScale(m_activeDevice.serial, scale, [this, scale](bool ok, const QString& d) {
                m_drawer->finishAnimScaleChange(ok, scale);
                m_drawer->appendRunLog(d);
            });
        } else {
            m_drawer->finishAnimScaleChange(false, scale);
        }
    });
    connect(m_drawer, &QuickToolsDrawer::iosSegmentedDraggingChanged, m_iosTouch, &IosTouchController::setSegmentedDragging);
    connect(m_drawer, &QuickToolsDrawer::schemaLaunchRequested, this, [this](const QString& uri) {
        auto done = [this](bool ok, const QString& detail) {
            m_drawer->finishSchemaLaunch(ok);
            m_drawer->appendRunLog((ok ? QStringLiteral("[Schema] ") : QStringLiteral("[Schema 失败] ")) + detail);
            if (!ok) showActionError(this, QStringLiteral("Schema 跳转失败"), detail);
        };
        if (m_activeDevice.platform == DevicePlatform::Android) m_adbManager->openDeepLink(m_activeDevice.serial, uri, done);
        else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) m_hdcManager->openDeepLink(m_activeDevice.serial, uri, done);
        else if (m_activeDevice.platform == DevicePlatform::iOS) m_iosManager->openDeepLink(m_activeDevice, uri, done);
        else done(false, QStringLiteral("未选中设备"));
    });
    connect(m_drawer, &QuickToolsDrawer::restartAdbRequested, this, [this]() {
        m_drawer->appendRunLog(QStringLiteral("[ADB] 正在执行 5037 自愈重启…"));
        m_adbManager->restartAdbServerAsync([this](bool ok, const QString& detail) {
            m_drawer->appendRunLog(QStringLiteral("[ADB] ") + detail);
            if (!ok) showActionError(this, QStringLiteral("重启 ADB 失败"), detail);
        });
    });

    // Start all device discovery managers
    m_adbManager->start();
    m_hdcManager->start();
    m_iosManager->start();
}

void MainWindow::rebuildUnifiedDeviceList() {
    m_allDevices.clear();
    m_allDevices += m_adbManager->devices();
    m_allDevices += m_hdcManager->devices();
    m_allDevices += m_iosManager->devices();

    const QString prevKey = m_activeDevice.uniqueKey();
    bool stillPresent = false;
    for (const auto& d : m_allDevices) {
        if (d.uniqueKey() == prevKey && !prevKey.isEmpty()) {
            m_activeDevice = d;
            stillPresent = true;
            break;
        }
    }

    if (!stillPresent) {
        if (!m_allDevices.isEmpty()) {
            // Auto-select first online device
            QString pickKey = m_allDevices.first().uniqueKey();
            for (const auto& d : m_allDevices) {
                if (d.isOnline()) {
                    pickKey = d.uniqueKey();
                    break;
                }
            }
            m_deviceSidebar->setDevices(m_allDevices, pickKey);
            selectDeviceByUniqueKey(pickKey);
            return;
        } else {
            m_activeDevice = DeviceInfo{};
            stopAllMirrorSessions();
            stopAllLogStreams();
            m_canvas->clearFrame(QStringLiteral("连接设备后自动开始投屏"));
        }
    }

    m_deviceSidebar->setDevices(m_allDevices, m_activeDevice.uniqueKey());
    m_deviceSidebar->setActiveDevice(m_activeDevice);
    updateActivityPill();
}

void MainWindow::selectDeviceByUniqueKey(const QString& key) {
    DeviceInfo found;
    for (const auto& d : m_allDevices) {
        if (d.uniqueKey() == key) {
            found = d;
            break;
        }
    }
    if (found.serial.isEmpty()) return;

    const bool changed = (found.uniqueKey() != m_activeDevice.uniqueKey());
    m_activeDevice = found;
    m_deviceSidebar->setDevices(m_allDevices, m_activeDevice.uniqueKey());
    m_deviceSidebar->setActiveDevice(m_activeDevice);

    const auto cap = m_activeDevice.capabilities();
    QString selectedEng = QStringLiteral("auto");
    if (m_activeDevice.platform == DevicePlatform::Android) selectedEng = AppConfig::instance().preferredEngine();
    else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) selectedEng = AppConfig::instance().harmonyEngine();
    else if (m_activeDevice.platform == DevicePlatform::iOS) selectedEng = AppConfig::instance().iosEngine();
    m_deviceSidebar->setEngineOptions(cap.inspectorEngines, selectedEng);

    m_propertyPanel->setDevice(m_activeDevice);
    m_drawer->setDevice(m_activeDevice);
    m_clipboardBar->setVisible(cap.supportsBidirectionalClipboard && !m_minimalDock->isVisible());
    m_canvas->setDeviceInfo(m_activeDevice.screenSize, m_activeDevice.densityDpi, cap.densityUnit);
    updateActivityPill();

    if (changed) {
        m_androidInspector->cancelPending();
        m_harmonyInspector->cancelPending();
        m_iosInspector->cancelPending();
        m_propertyPanel->clearEngineFallbackNotice();
        m_currentArena.reset();
        m_canvas->setViewTree({});
        m_viewTreePanel->setArena({});
        m_propertyPanel->setArena({});
        stopAllLogStreams();
        startMirrorForActiveDevice();
    }
}

void MainWindow::startMirrorForActiveDevice() {
    stopAllMirrorSessions();
    if (!m_activeDevice.isOnline()) {
        m_canvas->clearFrame(QStringLiteral("设备状态: %1（请在设备上授权/信任）").arg(m_activeDevice.state));
        return;
    }

    m_canvas->clearFrame(QStringLiteral("正在连接 %1 投屏…").arg(m_activeDevice.displayName()));
    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_scrcpySession->start(m_activeDevice.serial);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hdcMirror->start(m_activeDevice.serial);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        if (m_activeDevice.isSimulator) {
            m_iosMirror->startSimulator(m_activeDevice.iosUdid);
        } else {
            m_iosMirror->startPhysicalDevice(m_activeDevice.iosUdid);
            m_iosTouch->setDevice(m_activeDevice.iosUdid, m_activeDevice.screenSize);
        }
    }
}

void MainWindow::stopAllMirrorSessions() {
    m_scrcpySession->stop();
    m_hdcMirror->stop();
    m_iosMirror->stop();
    m_iosTouch->clearDevice();
}

void MainWindow::startLogStreamForActiveDevice() {
    stopAllLogStreams();
    if (!m_activeDevice.isOnline()) return;

    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_logcatStreamer->start(m_activeDevice.serial);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hilogStreamer->start(m_activeDevice.serial);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        m_iosSyslog->start(m_activeDevice.iosUdid, m_activeDevice.isSimulator);
    }
    m_drawer->logcatPanel()->setStreaming(true);
}

void MainWindow::stopAllLogStreams() {
    m_logcatStreamer->stop();
    m_hilogStreamer->stop();
    m_iosSyslog->stop();
    m_drawer->logcatPanel()->setStreaming(false);
}

void MainWindow::triggerGrabViewTree() {
    if (!m_activeDevice.isOnline()) {
        showActionError(this, QStringLiteral("无法抓树"), QStringLiteral("请先连接并选中一台在线设备"));
        return;
    }
    m_propertyPanel->clearEngineFallbackNotice();
    m_grabTreeBtn->setBusy(true, QStringLiteral("抓取中…"));
    if (AppConfig::instance().freezeOnInspect()) {
        m_freezeToggleBtn->setChecked(true);
    }

    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_androidInspector->grabViewTree(m_activeDevice.serial, AppConfig::instance().preferredEngine());
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_harmonyInspector->grabViewTree(m_activeDevice.serial, AppConfig::instance().harmonyEngine());
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        m_iosInspector->grabViewTree(m_activeDevice.iosUdid, m_activeDevice.isSimulator,
                                     AppConfig::instance().iosEngine());
    }
}

void MainWindow::triggerRefreshPageStack() {
    if (!m_activeDevice.isOnline()) return;
    m_drawer->pageStackPanel()->setLoading(true);

    auto cb = [this](bool ok, const PageStackSnapshot& snap, const QString& err) {
        m_drawer->pageStackPanel()->setLoading(false);
        if (ok) {
            m_drawer->pageStackPanel()->setSnapshot(snap);
            if (!err.isEmpty()) m_drawer->appendRunLog(err);
        } else {
            m_drawer->appendRunLog(QStringLiteral("[页面栈失败] ") + err);
            showActionError(this, QStringLiteral("刷新页面栈失败"), err);
        }
    };

    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_androidInspector->grabPageStack(m_activeDevice.serial, cb);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_harmonyInspector->grabPageStack(m_activeDevice.serial, cb);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        m_iosInspector->grabPageStack(m_activeDevice.iosUdid, m_activeDevice.isSimulator,
                                      AppConfig::instance().iosEngine(), cb);
    }
}

void MainWindow::triggerInstallPackageDialog() {
    if (!m_activeDevice.isOnline()) return;
    const QString filter = QStringLiteral("安装包 (*.apk *.hap *.hsp *.ipa *.app)");
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择安装包"),
                                                      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                      filter);
    if (!path.isEmpty()) {
        installPackageFile(path);
    }
}

void MainWindow::installPackageFile(const QString& filePath) {
    if (!m_activeDevice.isOnline()) {
        showActionError(this, QStringLiteral("安装失败"), QStringLiteral("请先连接在线设备"));
        return;
    }
    m_drawer->appendRunLog(QStringLiteral("[装包] 开始安装: ") + filePath);
    auto done = [this](bool ok, const QString& detail) {
        m_drawer->appendRunLog((ok ? QStringLiteral("[装包成功] ") : QStringLiteral("[装包失败] ")) + detail);
        if (!ok) showActionError(this, QStringLiteral("安装应用失败"), detail);
    };
    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_adbManager->installApk(m_activeDevice.serial, filePath, done);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hdcManager->installHap(m_activeDevice.serial, filePath, done);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        m_iosManager->installApp(m_activeDevice, filePath, done);
    }
}

void MainWindow::triggerScreenshot() {
    if (!m_activeDevice.isOnline()) return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString path = dir + QStringLiteral("/droidlens_%1.png")
                                   .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));

    auto done = [this](bool ok, const QString& detail) {
        m_drawer->appendRunLog((ok ? QStringLiteral("[截屏已保存] ") : QStringLiteral("[截屏失败] ")) + detail);
        if (!ok) showActionError(this, QStringLiteral("截屏失败"), detail);
    };

    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_adbManager->captureScreenshot(m_activeDevice.serial, path, done);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hdcManager->captureScreenshot(m_activeDevice.serial, path, done);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        if (m_activeDevice.isSimulator) {
            m_iosManager->captureSimulatorScreenshot(m_activeDevice.iosUdid, path, done);
        } else {
            const QImage frame = m_canvas->currentFrame();
            done(!frame.isNull() && frame.save(path, "PNG"), !frame.isNull() ? path : QStringLiteral("当前无投屏帧"));
        }
    }
}

void MainWindow::triggerClearAppData() {
    const QString pkg = !m_activeDevice.currentPackage.isEmpty()
                            ? m_activeDevice.currentPackage
                            : (m_currentArena ? m_currentArena->packageName() : QString());
    if (pkg.isEmpty()) {
        showActionError(this, QStringLiteral("无法清除数据"), QStringLiteral("未识别当前前台应用包名"));
        return;
    }
    auto done = [this](bool ok, const QString& detail) {
        m_drawer->appendRunLog((ok ? QStringLiteral("[清数据] ") : QStringLiteral("[清数据失败] ")) + detail);
        if (!ok) showActionError(this, QStringLiteral("清除应用数据失败"), detail);
    };
    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_adbManager->clearAppData(m_activeDevice.serial, pkg, done);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hdcManager->clearAppData(m_activeDevice.serial, pkg, done);
    }
}

void MainWindow::triggerForceStopApp() {
    const QString pkg = !m_activeDevice.currentPackage.isEmpty()
                            ? m_activeDevice.currentPackage
                            : (m_currentArena ? m_currentArena->packageName() : QString());
    if (pkg.isEmpty()) {
        showActionError(this, QStringLiteral("无法强杀应用"), QStringLiteral("未识别当前前台应用包名"));
        return;
    }
    auto done = [this](bool ok, const QString& detail) {
        m_drawer->appendRunLog((ok ? QStringLiteral("[强杀] ") : QStringLiteral("[强杀失败] ")) + detail);
        if (!ok) showActionError(this, QStringLiteral("强杀应用失败"), detail);
    };
    if (m_activeDevice.platform == DevicePlatform::Android) {
        m_adbManager->forceStopApp(m_activeDevice.serial, pkg, done);
    } else if (m_activeDevice.platform == DevicePlatform::HarmonyNext) {
        m_hdcManager->forceStopApp(m_activeDevice.serial, pkg, done);
    } else if (m_activeDevice.platform == DevicePlatform::iOS) {
        m_iosManager->forceStopApp(m_activeDevice, pkg, done);
    }
}

void MainWindow::setCanvasMode(int modeIdx) {
    m_modeInteractBtn->setChecked(modeIdx == 0);
    m_modeInspectBtn->setChecked(modeIdx == 1);
    m_modeMeasureBtn->setChecked(modeIdx == 2);
    m_canvas->setMode(static_cast<CanvasMode>(modeIdx));
}

void MainWindow::setPaneVisible(int paneIdx, bool visible) {
    if (paneIdx == 0) {
        m_deviceSidebar->setVisible(visible);
        m_toggleSidebarBtn->setChecked(visible);
    } else if (paneIdx == 1) {
        m_viewTreePanel->setVisible(visible);
        m_toggleTreeBtn->setChecked(visible);
    } else if (paneIdx == 3) {
        m_propertyPanel->setVisible(visible);
        m_togglePropBtn->setChecked(visible);
    }
    updateMinimalModeState();
}

void MainWindow::updateMinimalModeState() {
    // Use !isHidden() instead of isVisible() so this evaluates accurately before MainWindow::show()
    const bool sVis = !m_deviceSidebar->isHidden();
    const bool tVis = !m_viewTreePanel->isHidden();
    const bool pVis = !m_propertyPanel->isHidden();
    const bool minimal = (!sVis && !tVis && !pVis);

    m_edgeLeftBtn->setVisible(!sVis || !tVis);
    m_edgeRightBtn->setVisible(!pVis);
    m_minimalDock->setVisible(minimal);
    m_bottomActionBar->setVisible(!minimal);
    m_clipboardBar->setVisible(!minimal && m_activeDevice.capabilities().supportsBidirectionalClipboard);
}

void MainWindow::updateActivityPill() {
    if (m_activeDevice.serial.isEmpty()) {
        m_activityPill->setText(QStringLiteral("○ 未连接设备 · %1 MB").arg(m_currentMemoryMb, 0, 'f', 0));
        return;
    }
    QStringList parts;
    parts << (QStringLiteral("● ") + m_activeDevice.displayName());
    if (!m_activeDevice.currentPackage.isEmpty()) {
        QString appPart = m_activeDevice.currentPackage;
        if (!m_activeDevice.currentActivity.isEmpty()) {
            appPart += QStringLiteral(" · ") + UiNode::computeShortClass(m_activeDevice.currentActivity);
        }
        parts << appPart;
    }
    parts << QStringLiteral("%1 FPS · %2 MB").arg(m_currentFps).arg(m_currentMemoryMb, 0, 'f', 0);
    m_activityPill->setText(parts.join(QStringLiteral("  |  ")));
}

void MainWindow::updateMemoryAndFpsStats() {
    m_currentFps = m_frameCountInWindow;
    m_frameCountInWindow = 0;
    m_currentMemoryMb = readProcessFootprintMb();
    updateActivityPill();
}

void MainWindow::refreshThemeIcons() {
    const auto& c = ThemeManager::instance().colors();
    m_toggleSidebarBtn->setIcon(IconFactory::makeToggle(IconId::SidebarLeft, c.textSecondary, c.accent, 15));
    m_grabTreeBtn->setIcon(IconFactory::make(IconId::Refresh, c.accent, 14));
    m_modeInteractBtn->setIcon(IconFactory::makeToggle(IconId::Cursor, c.textSecondary, c.accent, 13));
    m_modeInspectBtn->setIcon(IconFactory::makeToggle(IconId::Crosshair, c.textSecondary, c.accent, 13));
    m_modeMeasureBtn->setIcon(IconFactory::makeToggle(IconId::Ruler, c.textSecondary, c.accent, 13));
    m_toggleTreeBtn->setIcon(IconFactory::makeToggle(IconId::TreePanel, c.textSecondary, c.accent, 15));
    m_togglePropBtn->setIcon(IconFactory::makeToggle(IconId::InspectorPanel, c.textSecondary, c.accent, 15));
    m_rulerToggleBtn->setIcon(IconFactory::makeToggle(IconId::Ruler, c.textSecondary, c.accent, 14));
    m_freezeToggleBtn->setIcon(IconFactory::makeToggle(IconId::Snowflake, c.textSecondary, c.accent, 14));
    m_boundsToggleBtn->setIcon(IconFactory::makeToggle(IconId::GridBounds, c.textSecondary, c.accent, 14));
    m_edgeLeftBtn->setIcon(IconFactory::make(IconId::ChevronRight, c.textSecondary, 12));
    m_edgeRightBtn->setIcon(IconFactory::make(IconId::ChevronLeft, c.textSecondary, 12));

    const IconId miniIcons[8] = {
        IconId::Back, IconId::Home, IconId::Recents, IconId::Camera,
        IconId::Refresh, IconId::Trash, IconId::Stop, IconId::SidebarLeft,
    };
    for (int i = 0; i < m_actionBtns.size() && i < 8; ++i) {
        m_actionBtns[i]->setIcon(IconFactory::make(miniIcons[i], i == 6 ? c.danger : c.textPrimary, 15));
    }

    const IconId dockIcons[7] = {
        IconId::Back, IconId::Home, IconId::Recents, IconId::Camera,
        IconId::Package, IconId::Trash, IconId::Stop,
    };
    for (int i = 0; i < m_dockActionBtns.size() && i < 7; ++i) {
        m_dockActionBtns[i]->setIcon(IconFactory::make(dockIcons[i], i == 6 ? c.danger : c.textPrimary, 15));
    }
}

} // namespace dl
