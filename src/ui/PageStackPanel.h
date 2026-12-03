#pragma once

#include "core/DeviceInfo.h"
#include "inspector/ActivityStackParser.h"

#include <QWidget>

class QLabel;
class QSplitter;
class QTreeWidget;
class QTreeWidgetItem;

namespace dl {

class BusyButton;

class PageStackPanel : public QWidget {
    Q_OBJECT
public:
    explicit PageStackPanel(QWidget* parent = nullptr);

    void setDevice(const DeviceInfo& device);
    void setLoading(bool loading);
    void setSnapshot(const PageStackSnapshot& snap);
    void clear();

signals:
    void refreshRequested();
    void launchComponentRequested(const QString& packageName, const QString& componentName);

private:
    void addFragmentItems(QTreeWidgetItem* parent, const QVector<FragmentNodeInfo>& fragments);

    DeviceInfo m_device;
    BusyButton* m_refreshBtn = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QSplitter* m_splitter = nullptr;
    QTreeWidget* m_tasksTree = nullptr;
    QTreeWidget* m_fragmentsTree = nullptr;
    QTreeWidget* m_windowsTree = nullptr;
};

} // namespace dl
