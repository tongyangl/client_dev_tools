#pragma once

#include "inspector/ViewTreeArena.h"

#include <QAbstractItemModel>
#include <QSortFilterProxyModel>

#include <memory>
#include <optional>

namespace dl {

class ViewTreeModel : public QAbstractItemModel {
    Q_OBJECT
public:
    static constexpr int NodeIdRole = Qt::UserRole + 1;
    static constexpr int CategoryRole = Qt::UserRole + 2;
    static constexpr int BadgeTextRole = Qt::UserRole + 3;
    static constexpr int DepthRole = Qt::UserRole + 4;

    explicit ViewTreeModel(QObject* parent = nullptr);

    void setArena(std::shared_ptr<ViewTreeArena> arena);
    std::shared_ptr<ViewTreeArena> arena() const { return m_arena; }

    QModelIndex indexForNodeId(uint32_t nodeId) const;
    uint32_t nodeIdForIndex(const QModelIndex& index) const;

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    std::shared_ptr<ViewTreeArena> m_arena;
};

class ViewTreeFilterProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit ViewTreeFilterProxy(QObject* parent = nullptr);

    void setKeyword(const QString& keyword);
    void setCategoryFilter(std::optional<ViewCategory> category);
    void setClickableOnly(bool clickableOnly);
    void setVisibleOnly(bool visibleOnly);
    bool hasActiveFilter() const;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    QString m_keyword;
    std::optional<ViewCategory> m_category;
    bool m_clickableOnly = false;
    bool m_visibleOnly = false;
};

class ViewGroupModel : public QAbstractItemModel {
    Q_OBJECT
public:
    static constexpr quintptr kGroupBucketBit = (quintptr(1) << 31);

    explicit ViewGroupModel(QObject* parent = nullptr);

    void setArena(std::shared_ptr<ViewTreeArena> arena);
    QModelIndex indexForNodeId(uint32_t nodeId) const;
    uint32_t nodeIdForIndex(const QModelIndex& index) const;

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    static constexpr int kBucketCount = 6;
    static QString bucketTitle(int bucketIdx);

    std::shared_ptr<ViewTreeArena> m_arena;
    QVector<uint32_t> m_buckets[kBucketCount];
};

} // namespace dl
