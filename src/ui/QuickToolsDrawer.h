#pragma once

#include "core/DeviceInfo.h"
#include "ui/LogcatPanel.h"
#include "ui/PageStackPanel.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;

namespace dl {

class BusyButton;

class QuickToolsDrawer : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxRunLogLines = 400;

    explicit QuickToolsDrawer(QWidget* parent = nullptr);

    void setDevice(const DeviceInfo& device);
    void openTab(int tabIndex);
    void setDrawerOpen(bool open);
    bool isDrawerOpen() const { return m_open; }
    int currentTabIndex() const;

    LogcatPanel* logcatPanel() const { return m_logcatPanel; }
    PageStackPanel* pageStackPanel() const { return m_pageStackPanel; }

    void appendRunLog(const QString& line);

    // Switch completion feedback (auto-rollback on failure)
    void finishLayoutBoundsToggle(bool ok, bool appliedState);
    void finishGpuOverdrawToggle(bool ok, bool appliedState);
    void finishAnimScaleChange(bool ok, double appliedScale);
    void finishSchemaLaunch(bool ok);

signals:
    void drawerOpenChanged(bool open, int tabIndex);
    void layoutBoundsToggled(bool enabled);
    void gpuOverdrawToggled(bool enabled);
    void animScaleChanged(double scale);
    void iosSegmentedDraggingChanged(bool enabled);
    void schemaLaunchRequested(const QString& uri);
    void restartAdbRequested();

private:
    DeviceInfo m_device;
    bool m_open = false;

    QPushButton* m_collapseBtn = nullptr;
    QTabWidget* m_tabs = nullptr;
    LogcatPanel* m_logcatPanel = nullptr;
    PageStackPanel* m_pageStackPanel = nullptr;

    // Tab 2: System debug switches
    QCheckBox* m_layoutBoundsCheck = nullptr;
    QCheckBox* m_gpuOverdrawCheck = nullptr;
    QComboBox* m_animScaleCombo = nullptr;
    QCheckBox* m_iosSegDragCheck = nullptr;
    QPushButton* m_restartAdbBtn = nullptr;
    bool m_prevLayoutBounds = false;
    bool m_prevGpuOverdraw = false;
    int m_prevAnimIdx = 2;

    // Tab 3: Schema DeepLink
    QLineEdit* m_schemaEdit = nullptr;
    BusyButton* m_schemaGoBtn = nullptr;

    // Tab 4: Run Log (capped at 400 lines)
    QPlainTextEdit* m_runLogEdit = nullptr;
};

} // namespace dl
