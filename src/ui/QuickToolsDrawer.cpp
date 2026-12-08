#include "ui/QuickToolsDrawer.h"

#include "core/AppConfig.h"
#include "ui/ActionFeedback.h"
#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace dl {

QuickToolsDrawer::QuickToolsDrawer(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(kCollapsedHeight);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Single unified full-width 34px tab strip (collapse chevron + 5 tabs on one clean row!)
    auto* strip = new QWidget(this);
    strip->setObjectName(QStringLiteral("DrawerTabStrip"));
    strip->setFixedHeight(kCollapsedHeight);
    auto* sl = new QHBoxLayout(strip);
    sl->setContentsMargins(8, 0, 10, 0);
    sl->setSpacing(2);

    m_collapseBtn = new QPushButton(QStringLiteral("▸"), strip);
    m_collapseBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_collapseBtn->setFixedSize(26, 26);
    m_collapseBtn->setStyleSheet(QStringLiteral("font-size: 14px; padding: 0px;"));
    m_collapseBtn->setToolTip(QStringLiteral("展开/收起底部调试抽屉"));
    connect(m_collapseBtn, &QPushButton::clicked, this, [this]() {
        setDrawerOpen(!m_open);
    });
    sl->addWidget(m_collapseBtn);

    const char* tabLabels[5] = {"Logcat", "页面栈", "系统开关", "Schema 跳转", "运行日志"};
    for (int i = 0; i < 5; ++i) {
        auto* btn = new QPushButton(QString::fromUtf8(tabLabels[i]), strip);
        btn->setProperty("role", QStringLiteral("drawerTab"));
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(kCollapsedHeight - 2);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (!m_open) {
                selectTabInternal(i);
                setDrawerOpen(true);
            } else if (m_currentTab == i) {
                setDrawerOpen(false);
            } else {
                selectTabInternal(i);
                emit drawerOpenChanged(m_open, m_currentTab);
            }
        });
        m_tabButtons.push_back(btn);
        sl->addWidget(btn);
    }
    sl->addStretch(1);
    root->addWidget(strip);

    m_stack = new QStackedWidget(this);
    m_stack->setVisible(false);

    // Tab 0: Logcat / HiLog / Syslog
    m_logcatPanel = new LogcatPanel(m_stack);
    m_stack->addWidget(m_logcatPanel);

    // Tab 1: Page Stack
    m_pageStackPanel = new PageStackPanel(m_stack);
    m_stack->addWidget(m_pageStackPanel);

    // Tab 2: System debug switches
    auto* switchTab = new QWidget(m_stack);
    auto* swLayout = new QFormLayout(switchTab);
    swLayout->setContentsMargins(16, 12, 16, 12);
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
    m_stack->addWidget(switchTab);

    // Tab 3: Schema DeepLink
    auto* schemaTab = new QWidget(m_stack);
    auto* schLayout = new QVBoxLayout(schemaTab);
    schLayout->setContentsMargins(16, 14, 16, 14);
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
    m_stack->addWidget(schemaTab);

    // Tab 4: Run Log (capped at 400 lines)
    m_runLogEdit = new QPlainTextEdit(m_stack);
    m_runLogEdit->setReadOnly(true);
    m_runLogEdit->setMaximumBlockCount(kMaxRunLogLines);
    QFont mono(QStringLiteral("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(11);
    m_runLogEdit->setFont(mono);
    m_stack->addWidget(m_runLogEdit);

    root->addWidget(m_stack, 1);

    selectTabInternal(0);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        refreshTabIcons();
    });
    refreshTabIcons();
}

void QuickToolsDrawer::refreshTabIcons() {
    const auto& c = ThemeManager::instance().colors();
    const IconId icons[5] = {IconId::Terminal, IconId::Layers, IconId::Sliders, IconId::Link, IconId::Settings};
    for (int i = 0; i < m_tabButtons.size() && i < 5; ++i) {
        m_tabButtons[i]->setIcon(IconFactory::makeToggle(icons[i], c.textSecondary, c.accent, 13));
    }
}

void QuickToolsDrawer::selectTabInternal(int idx) {
    if (idx < 0 || idx >= m_tabButtons.size()) return;
    m_currentTab = idx;
    m_stack->setCurrentIndex(idx);
    for (int i = 0; i < m_tabButtons.size(); ++i) {
        m_tabButtons[i]->setChecked(m_open && i == idx);
    }
}

void QuickToolsDrawer::setDevice(const DeviceInfo& device) {
    m_device = device;
    const auto cap = device.capabilities();
    if (!m_tabButtons.isEmpty()) {
        m_tabButtons[0]->setText(cap.logToolName);
    }
    m_logcatPanel->setDevice(device);
    m_pageStackPanel->setDevice(device);

    m_layoutBoundsCheck->setVisible(cap.supportsLayoutBoundsSwitch);
    m_gpuOverdrawCheck->setVisible(cap.supportsGpuOverdrawSwitch);
    m_animScaleCombo->setVisible(cap.supportsAnimScaleSwitch);
    m_restartAdbBtn->setVisible(cap.supportsAdbServerRestart);
    m_iosSegDragCheck->setVisible(device.platform == DevicePlatform::iOS && !device.isSimulator);
}

void QuickToolsDrawer::openTab(int tabIndex) {
    if (tabIndex < 0 || tabIndex >= m_tabButtons.size()) return;
    if (m_open && m_currentTab == tabIndex) {
        setDrawerOpen(false);
        return;
    }
    selectTabInternal(tabIndex);
    setDrawerOpen(true);
}

void QuickToolsDrawer::setDrawerOpen(bool open) {
    m_open = open;
    m_stack->setVisible(open);
    m_collapseBtn->setText(open ? QStringLiteral("▾") : QStringLiteral("▸"));
    for (int i = 0; i < m_tabButtons.size(); ++i) {
        m_tabButtons[i]->setChecked(m_open && i == m_currentTab);
    }
    emit drawerOpenChanged(m_open, m_currentTab);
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
