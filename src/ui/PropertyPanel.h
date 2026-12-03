#pragma once

#include "core/DeviceInfo.h"
#include "inspector/ViewTreeArena.h"
#include "ui/BoxModelWidget.h"
#include "ui/RuntimeEditPanel.h"

#include <QWidget>

#include <memory>

class QLabel;
class QPushButton;
class QTableWidget;

namespace dl {

class PropertyPanel : public QWidget {
    Q_OBJECT
public:
    explicit PropertyPanel(QWidget* parent = nullptr);

    void setDevice(const DeviceInfo& device);
    void setArena(std::shared_ptr<ViewTreeArena> arena);
    void setSelectedNode(uint32_t nodeId);
    void setPixelSample(const QPoint& devicePos, const QColor& color, const QImage& patch3x3);
    void setEngineFallbackNotice(const QString& notice);
    void clearEngineFallbackNotice();

    RuntimeEditPanel* runtimeEditPanel() const { return m_runtimeEdit; }

signals:
    void hidePanelRequested();
    void statusFeedback(const QString& message);

private:
    void populateProperties(const UiNode& node);
    void addPropRow(const QString& key, const QString& value, bool colorSwatch = false);

    DeviceInfo m_device;
    std::shared_ptr<ViewTreeArena> m_arena;
    uint32_t m_selectedNodeId = kInvalidNode;

    QLabel* m_engineBadge = nullptr;
    QLabel* m_engineNotice = nullptr;
    QLabel* m_summaryClass = nullptr;
    QLabel* m_summaryId = nullptr;
    QPushButton* m_copyIdBtn = nullptr;
    QPushButton* m_locatorBtn1 = nullptr;
    QPushButton* m_locatorBtn2 = nullptr;

    BoxModelWidget* m_boxModel = nullptr;
    QTableWidget* m_table = nullptr;
    RuntimeEditPanel* m_runtimeEdit = nullptr;
};

} // namespace dl
