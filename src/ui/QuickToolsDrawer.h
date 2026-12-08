#pragma once

#include "core/DeviceInfo.h"
#include "ui/LogcatPanel.h"
#include "ui/PageStackPanel.h"

#include <QVector>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

namespace dl {

class BusyButton;

class QuickToolsDrawer : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxRunLogLines = 400;
    static constexpr int kCollapsedHeight = 34;

    explicit QuickToolsDrawer(QWidget* parent = nullptr);

    void setDevice(const DeviceInfo& device);
    void openTab(int tabIndex);
    void setDrawerOpen(bool open);
    bool isDrawerOpen() const { return m_open; }
    int currentTabIndex() const { return m_currentTab; }

    LogcatPanel* logcatPanel() const { return m_logcatPanel; }
    PageStackPanel* pageStackPanel() const { return m_pageStackPanel; }

    void appendRunLog(const QString& line);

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
    void selectTabInternal(int idx);
    void refreshTabIcons();

    DeviceInfo m_device;
    bool m_open = false;
    int m_currentTab = 0;

    QPushButton* m_collapseBtn = nullptr;
    QVector<QPushButton*> m_tabButtons;
    QStackedWidget* m_stack = nullptr;
    LogcatPanel* m_logcatPanel = nullptr;
    PageStackPanel* m_pageStackPanel = nullptr;

    QCheckBox* m_layoutBoundsCheck = nullptr;
    QCheckBox* m_gpuOverdrawCheck = nullptr;
    QComboBox* m_animScaleCombo = nullptr;
    QCheckBox* m_iosSegDragCheck = nullptr;
    QPushButton* m_restartAdbBtn = nullptr;
    bool m_prevLayoutBounds = false;
    bool m_prevGpuOverdraw = false;
    int m_prevAnimIdx = 2;

    QLineEdit* m_schemaEdit = nullptr;
    BusyButton* m_schemaGoBtn = nullptr;

    QPlainTextEdit* m_runLogEdit = nullptr;
};

} // namespace dl
