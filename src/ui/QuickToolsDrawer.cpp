#include "ui/QuickToolsDrawer.h"

#include "core/AppConfig.h"
#include "ui/ActionFeedback.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace dl {

QuickToolsDrawer::QuickToolsDrawer(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(28);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header strip
    auto* strip = new QWidget(this);
    strip->setObjectName(QStringLiteral("PanelHeader"));
    strip->setFixedHeight(28);
    auto* sl = new QHBoxLayout(strip);
    sl->setContentsMargins(8, 0, 8, 0);

    m_collapseBtn = new QPushButton(QStringLiteral("▸ 底部调试抽屉"), strip);
    m_collapseBtn->setProperty("role", QStringLiteral("sidebarTool"));
    connect(m_collapseBtn, &QPushButton::clicked, this, [this]() {
        setDrawerOpen(!m_open);
    });
    sl->addWidget(m_collapseBtn);
    sl->addStretch(1);
    root->addWidget(strip);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setVisible(false);

    // Tab 0: Logcat / HiLog / Syslog
    m_logcatPanel = new LogcatPanel(m_tabs);
    m_tabs->addTab(m_logcatPanel, QStringLiteral("Logcat"));

    // Tab 1: Page Stack
    m_pageStackPanel = new PageStackPanel(m_tabs);
    m_tabs->addTab(m_pageStackPanel, QStringLiteral("页面栈"));

    // Tab 2: System debug switches
    auto* switchTab = new QWidget(m_tabs);
    auto* swLayout = new QFormLayout(switchTab);
    swLayout->setContentsMargins(14, 12, 14, 12);
    swLayout->setSpacing(10);

    m_layoutBoundsCheck = new QCheckBox(QStringLiteral("显示布局边界"), switchTab);
    connect(m_layoutBoundsCheck, &QCheckBox::clicked, this, [this](bool checked) {
        m_layoutBoundsCheck->setEnabled(false);
        emit layoutBoundsToggled(checked);
    });

    m_gpuOverdrawCheck = new QCheckBox(QStringLiteral("显示 GPU 过度绘制"), switchTab);
    connect(m_gpuOverdrawCheck, &QCheckBox::clicked, this, [this](bool checked) {
        m_gpuOverdrawCheck->setEnabled(false);
        emit gpuOverdrawToggled(checked);
    });

    m_animScaleCombo = new QComboBox(switchTab);
    m_animScaleCombo->addItem(QStringLiteral("关闭 (0x)"), 0.0);
    m_animScaleCombo->addItem(QStringLiteral("0.5x"), 0.5);
    m_animScaleCombo->addItem(QStringLiteral("正常 (1.0x)"), 1.0);
    m_animScaleCombo->addItem(QStringLiteral("慢速 (2.0x)"), 2.0);
    m_animScaleCombo->addItem(QStringLiteral("极慢 (5.0x)"), 5.0);
    m_animScaleCombo->setCurrentIndex(2);
    connect(m_animScaleCombo, &QComboBox::activated, this, [this](int idx) {
        m_animScaleCombo->setEnabled(false);
        emit animScaleChanged(m_animScaleCombo->itemData(idx).toDouble());
    });

    m_iosSegDragCheck = new QCheckBox(QStringLiteral("iOS 真机 WDA 80ms 分段低延迟拖动（关闭则用完整手势）"), switchTab);
    m_iosSegDragCheck->setChecked(AppConfig::instance().iosSegmentedDragging());
    connect(m_iosSegDragCheck, &QCheckBox::toggled, this, [this](bool checked) {
        AppConfig::instance().setIosSegmentedDragging(checked);
        emit iosSegmentedDraggingChanged(checked);
    });

    m_restartAdbBtn = new QPushButton(QStringLiteral("重启 ADB 服务 (5037 自愈)"), switchTab);
    m_restartAdbBtn->setProperty("role", QStringLiteral("danger"));
    connect(m_restartAdbBtn, &QPushButton::clicked, this, &QuickToolsDrawer::restartAdbRequested);

    swLayout->addRow(QStringLiteral("布局调试"), m_layoutBoundsCheck);
    swLayout->addRow(QStringLiteral("渲染调试"), m_gpuOverdrawCheck);
    swLayout->addRow(QStringLiteral("动画倍速"), m_animScaleCombo);
    swLayout->addRow(QStringLiteral("iOS 反控"), m_iosSegDragCheck);
    swLayout->addRow(QStringLiteral("ADB 维护"), m_restartAdbBtn);
    m_tabs->addTab(switchTab, QStringLiteral("系统开关"));

    // Tab 3: Schema DeepLink
    auto* schemaTab = new QWidget(m_tabs);
    auto* schLayout = new QVBoxLayout(schemaTab);
    schLayout->setContentsMargins(14, 14, 14, 14);
    schLayout->setSpacing(8);
    auto* schRow = new QHBoxLayout();
    m_schemaEdit = new QLineEdit(schemaTab);
    m_schemaEdit->setPlaceholderText(QStringLiteral("输入 DeepLink / Universal Link / Schema URI，例如 myapp://detail?id=1"));
    m_schemaGoBtn = new BusyButton(QStringLiteral("立即跳转"), schemaTab);
    m_schemaGoBtn->setProperty("role", QStringLiteral("accentSolid"));
    connect(m_schemaGoBtn, &QPushButton::clicked, this, [this]() {
        const QString uri = m_schemaEdit->text().trimmed();
        if (uri.isEmpty()) return;
        m_schemaGoBtn->setBusy(true, QStringLiteral("跳转中…"));
        emit schemaLaunchRequested(uri);
    });
    connect(m_schemaEdit, &QLineEdit::returnPressed, m_schemaGoBtn, &QPushButton::click);
    schRow->addWidget(m_schemaEdit, 1);
    schRow->addWidget(m_schemaGoBtn);
    schLayout->addLayout(schRow);
    schLayout->addStretch(1);
    m_tabs->addTab(schemaTab, QStringLiteral("Schema 跳转"));

    // Tab 4: Run Log (capped at 400 lines)
    m_runLogEdit = new QPlainTextEdit(m_tabs);
    m_runLogEdit->setReadOnly(true);
    m_runLogEdit->setMaximumBlockCount(kMaxRunLogLines);
    QFont mono(QStringLiteral("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(11);
    m_runLogEdit->setFont(mono);
    m_tabs->addTab(m_runLogEdit, QStringLiteral("运行日志"));

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int idx) {
        emit drawerOpenChanged(m_open, idx);
    });

    root->addWidget(m_tabs, 1);
}

void QuickToolsDrawer::setDevice(const DeviceInfo& device) {
    m_device = device;
    const auto cap = device.capabilities();
    m_tabs->setTabText(0, cap.logToolName);
    m_logcatPanel->setDevice(device);
    m_pageStackPanel->setDevice(device);

    m_layoutBoundsCheck->setVisible(cap.supportsLayoutBoundsSwitch);
    m_gpuOverdrawCheck->setVisible(cap.supportsGpuOverdrawSwitch);
    m_animScaleCombo->setVisible(cap.supportsAnimScaleSwitch);
    m_restartAdbBtn->setVisible(cap.supportsAdbServerRestart);
    m_iosSegDragCheck->setVisible(device.platform == DevicePlatform::iOS && !device.isSimulator);
}

void QuickToolsDrawer::openTab(int tabIndex) {
    if (tabIndex >= 0 && tabIndex < m_tabs->count()) {
        if (m_open && m_tabs->currentIndex() == tabIndex) {
            setDrawerOpen(false);
            return;
        }
        m_tabs->setCurrentIndex(tabIndex);
        setDrawerOpen(true);
    }
}

void QuickToolsDrawer::setDrawerOpen(bool open) {
    m_open = open;
    m_tabs->setVisible(open);
    m_collapseBtn->setText(open ? QStringLiteral("▾ 底部调试抽屉") : QStringLiteral("▸ 底部调试抽屉"));
    emit drawerOpenChanged(m_open, m_tabs->currentIndex());
}

int QuickToolsDrawer::currentTabIndex() const {
    return m_tabs->currentIndex();
}

void QuickToolsDrawer::appendRunLog(const QString& line) {
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_runLogEdit->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
}

void QuickToolsDrawer::finishLayoutBoundsToggle(bool ok, bool appliedState) {
    m_layoutBoundsCheck->setEnabled(true);
    if (ok) {
        m_prevLayoutBounds = appliedState;
        m_layoutBoundsCheck->setChecked(appliedState);
    } else {
        m_layoutBoundsCheck->setChecked(m_prevLayoutBounds);
    }
}

void QuickToolsDrawer::finishGpuOverdrawToggle(bool ok, bool appliedState) {
    m_gpuOverdrawCheck->setEnabled(true);
    if (ok) {
        m_prevGpuOverdraw = appliedState;
        m_gpuOverdrawCheck->setChecked(appliedState);
    } else {
        m_gpuOverdrawCheck->setChecked(m_prevGpuOverdraw);
    }
}

void QuickToolsDrawer::finishAnimScaleChange(bool ok, double appliedScale) {
    m_animScaleCombo->setEnabled(true);
    if (ok) {
        for (int i = 0; i < m_animScaleCombo->count(); ++i) {
            if (qAbs(m_animScaleCombo->itemData(i).toDouble() - appliedScale) < 0.01) {
                m_prevAnimIdx = i;
                m_animScaleCombo->setCurrentIndex(i);
                break;
            }
        }
    } else {
        m_animScaleCombo->setCurrentIndex(m_prevAnimIdx);
    }
}

void QuickToolsDrawer::finishSchemaLaunch(bool) {
    m_schemaGoBtn->setBusy(false);
}

} // namespace dl
