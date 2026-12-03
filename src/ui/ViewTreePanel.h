#pragma once

#include "inspector/ViewTreeArena.h"
#include "ui/ViewTreeModel.h"

#include <QStyledItemDelegate>
#include <QWidget>

#include <memory>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeView;

namespace dl {

class ColorCodedTreeDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ColorCodedTreeDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

class ViewTreePanel : public QWidget {
    Q_OBJECT
public:
    explicit ViewTreePanel(QWidget* parent = nullptr);

    void setArena(std::shared_ptr<ViewTreeArena> arena);
    void selectNode(uint32_t nodeId);
    void setFilterKeyword(const QString& keyword);
    void setOverlapHint(int index, int count);

signals:
    void nodeSelected(uint32_t nodeId);
    void nodeContextMenuRequested(uint32_t nodeId, const QPoint& globalPos);
    void hidePanelRequested();

private:
    void applyFilters();
    void updateMode(bool groupMode);
    void updateStatsLabel();

    std::shared_ptr<ViewTreeArena> m_arena;
    ViewTreeModel* m_treeModel = nullptr;
    ViewTreeFilterProxy* m_proxy = nullptr;
    ViewGroupModel* m_groupModel = nullptr;
    bool m_groupMode = false;
    bool m_syncingSelection = false;

    QPushButton* m_treeModeBtn = nullptr;
    QPushButton* m_groupModeBtn = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QVector<QPushButton*> m_categoryChips;
    std::optional<ViewCategory> m_activeCategory;
    QCheckBox* m_visibleOnlyCheck = nullptr;
    QCheckBox* m_clickableOnlyCheck = nullptr;
    QLabel* m_statsLabel = nullptr;
    QTreeView* m_treeView = nullptr;
    QLabel* m_overlapHint = nullptr;
};

} // namespace dl
