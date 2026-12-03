#include "ui/ViewTreeModel.h"

namespace dl {

// ============================================================================
// ViewTreeModel (Zero-copy over ViewTreeArena)
// ============================================================================

ViewTreeModel::ViewTreeModel(QObject* parent) : QAbstractItemModel(parent) {}

void ViewTreeModel::setArena(std::shared_ptr<ViewTreeArena> arena) {
    beginResetModel();
    m_arena = std::move(arena);
    endResetModel();
}

QModelIndex ViewTreeModel::indexForNodeId(uint32_t nodeId) const {
    if (!m_arena) return {};
    const UiNode* n = m_arena->node(nodeId);
    if (!n) return {};
    return createIndex(static_cast<int>(n->rowInParent), 0, static_cast<quintptr>(nodeId));
}

uint32_t ViewTreeModel::nodeIdForIndex(const QModelIndex& index) const {
    if (!index.isValid() || !m_arena) return kInvalidNode;
    return static_cast<uint32_t>(index.internalId());
}

QModelIndex ViewTreeModel::index(int row, int column, const QModelIndex& parent) const {
    if (!m_arena || column != 0 || row < 0) return {};
    const uint32_t parentId = parent.isValid() ? static_cast<uint32_t>(parent.internalId()) : kInvalidNode;
    const uint32_t childId = m_arena->childAt(parentId, static_cast<uint32_t>(row));
    if (childId == kInvalidNode) return {};
    return createIndex(row, 0, static_cast<quintptr>(childId));
}

QModelIndex ViewTreeModel::parent(const QModelIndex& child) const {
    if (!child.isValid() || !m_arena) return {};
    const UiNode* n = m_arena->node(static_cast<uint32_t>(child.internalId()));
    if (!n || n->parent == kInvalidNode) return {};
    const UiNode* p = m_arena->node(n->parent);
    if (!p) return {};
    return createIndex(static_cast<int>(p->rowInParent), 0, static_cast<quintptr>(p->id));
}

int ViewTreeModel::rowCount(const QModelIndex& parent) const {
    if (!m_arena) return 0;
    if (!parent.isValid()) {
        return static_cast<int>(m_arena->roots().size());
    }
    const UiNode* n = m_arena->node(static_cast<uint32_t>(parent.internalId()));
    return n ? static_cast<int>(n->childCount) : 0;
}

int ViewTreeModel::columnCount(const QModelIndex&) const {
    return 1;
}

QVariant ViewTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || !m_arena) return {};
    const UiNode* n = m_arena->node(static_cast<uint32_t>(index.internalId()));
    if (!n) return {};

    switch (role) {
    case Qt::DisplayRole:
        return n->displayTitle();
    case Qt::ToolTipRole:
        return QStringLiteral("%1\nID: %2\nBounds: [%3,%4][%5,%6]")
            .arg(n->className, n->resourceId.isEmpty() ? QStringLiteral("—") : n->resourceId)
            .arg(n->bounds.left()).arg(n->bounds.top())
            .arg(n->bounds.right() + 1).arg(n->bounds.bottom() + 1);
    case NodeIdRole:
        return static_cast<uint>(n->id);
    case CategoryRole:
        return static_cast<int>(n->category());
    case BadgeTextRole:
        return n->badgeText();
    case DepthRole:
        return static_cast<int>(n->depth);
    default:
        return {};
    }
}

// ============================================================================
// ViewTreeFilterProxy
// ============================================================================

ViewTreeFilterProxy::ViewTreeFilterProxy(QObject* parent) : QSortFilterProxyModel(parent) {
    setRecursiveFilteringEnabled(true);
}

void ViewTreeFilterProxy::setKeyword(const QString& keyword) {
    m_keyword = keyword.trimmed();
    invalidateFilter();
}

void ViewTreeFilterProxy::setCategoryFilter(std::optional<ViewCategory> category) {
    m_category = category;
    invalidateFilter();
}

void ViewTreeFilterProxy::setClickableOnly(bool clickableOnly) {
    m_clickableOnly = clickableOnly;
    invalidateFilter();
}

void ViewTreeFilterProxy::setVisibleOnly(bool visibleOnly) {
    m_visibleOnly = visibleOnly;
    invalidateFilter();
}

bool ViewTreeFilterProxy::hasActiveFilter() const {
    return !m_keyword.isEmpty() || m_category.has_value() || m_clickableOnly || m_visibleOnly;
}

bool ViewTreeFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const {
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) return false;

    const auto* treeModel = qobject_cast<const ViewTreeModel*>(sourceModel());
    if (!treeModel || !treeModel->arena()) {
        // Group model fallback
        const uint32_t id = idx.data(ViewTreeModel::NodeIdRole).toUInt();
        if (id == kInvalidNode) return true;
        return m_keyword.isEmpty() || idx.data(Qt::DisplayRole).toString().contains(m_keyword, Qt::CaseInsensitive);
    }

    const uint32_t nodeId = treeModel->nodeIdForIndex(idx);
    const UiNode* n = treeModel->arena()->node(nodeId);
    if (!n) return false;

    if (m_visibleOnly && !n->isVisible()) return false;
    if (m_clickableOnly && !n->isClickable()) return false;
    if (m_category.has_value() && n->category() != *m_category) return false;

    if (!m_keyword.isEmpty()) {
        return n->resourceId.contains(m_keyword, Qt::CaseInsensitive) ||
               n->shortId.contains(m_keyword, Qt::CaseInsensitive) ||
               n->className.contains(m_keyword, Qt::CaseInsensitive) ||
               n->shortClass.contains(m_keyword, Qt::CaseInsensitive) ||
               n->text.contains(m_keyword, Qt::CaseInsensitive) ||
               n->contentDesc.contains(m_keyword, Qt::CaseInsensitive) ||
               n->memAddr.contains(m_keyword, Qt::CaseInsensitive);
    }
    return true;
}

// ============================================================================
// ViewGroupModel (6 fixed category buckets, internalId bit 31 = group header)
// ============================================================================

ViewGroupModel::ViewGroupModel(QObject* parent) : QAbstractItemModel(parent) {}

QString ViewGroupModel::bucketTitle(int bucketIdx) {
    switch (static_cast<ViewCategory>(bucketIdx)) {
    case ViewCategory::Button:    return QStringLiteral("按钮 (Button)");
    case ViewCategory::Image:     return QStringLiteral("图片 (Image)");
    case ViewCategory::Text:      return QStringLiteral("文本 (Text)");
    case ViewCategory::List:      return QStringLiteral("列表 (List)");
    case ViewCategory::Container: return QStringLiteral("容器 (Container)");
    case ViewCategory::Other:     return QStringLiteral("其他 (Other)");
    }
    return QStringLiteral("其他");
}

void ViewGroupModel::setArena(std::shared_ptr<ViewTreeArena> arena) {
    beginResetModel();
    m_arena = std::move(arena);
    for (int i = 0; i < kBucketCount; ++i) m_buckets[i].clear();
    if (m_arena) {
        for (const UiNode& n : m_arena->nodes()) {
            const int b = static_cast<int>(n.category());
            if (b >= 0 && b < kBucketCount) {
                m_buckets[b].push_back(n.id);
            }
        }
    }
    endResetModel();
}

QModelIndex ViewGroupModel::indexForNodeId(uint32_t nodeId) const {
    if (!m_arena) return {};
    const UiNode* n = m_arena->node(nodeId);
    if (!n) return {};
    const int b = static_cast<int>(n->category());
    if (b < 0 || b >= kBucketCount) return {};
    const qsizetype row = m_buckets[b].indexOf(nodeId);
    if (row < 0) return {};
    return createIndex(static_cast<int>(row), 0, static_cast<quintptr>(nodeId));
}

uint32_t ViewGroupModel::nodeIdForIndex(const QModelIndex& index) const {
    if (!index.isValid()) return kInvalidNode;
    if ((index.internalId() & kGroupBucketBit) != 0) return kInvalidNode;
    return static_cast<uint32_t>(index.internalId());
}

QModelIndex ViewGroupModel::index(int row, int column, const QModelIndex& parent) const {
    if (!m_arena || column != 0 || row < 0) return {};
    if (!parent.isValid()) {
        if (row >= kBucketCount) return {};
        return createIndex(row, 0, kGroupBucketBit | static_cast<quintptr>(row));
    }
    if ((parent.internalId() & kGroupBucketBit) != 0) {
        const int b = static_cast<int>(parent.internalId() & ~kGroupBucketBit);
        if (b >= 0 && b < kBucketCount && row < m_buckets[b].size()) {
            return createIndex(row, 0, static_cast<quintptr>(m_buckets[b][row]));
        }
    }
    return {};
}

QModelIndex ViewGroupModel::parent(const QModelIndex& child) const {
    if (!child.isValid() || !m_arena) return {};
    if ((child.internalId() & kGroupBucketBit) != 0) return {};
    const UiNode* n = m_arena->node(static_cast<uint32_t>(child.internalId()));
    if (!n) return {};
    const int b = static_cast<int>(n->category());
    return createIndex(b, 0, kGroupBucketBit | static_cast<quintptr>(b));
}

int ViewGroupModel::rowCount(const QModelIndex& parent) const {
    if (!m_arena) return 0;
    if (!parent.isValid()) return kBucketCount;
    if ((parent.internalId() & kGroupBucketBit) != 0) {
        const int b = static_cast<int>(parent.internalId() & ~kGroupBucketBit);
        return (b >= 0 && b < kBucketCount) ? static_cast<int>(m_buckets[b].size()) : 0;
    }
    return 0;
}

int ViewGroupModel::columnCount(const QModelIndex&) const {
    return 1;
}

QVariant ViewGroupModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || !m_arena) return {};
    if ((index.internalId() & kGroupBucketBit) != 0) {
        const int b = static_cast<int>(index.internalId() & ~kGroupBucketBit);
        if (role == Qt::DisplayRole) {
            return QStringLiteral("%1 (%2)").arg(bucketTitle(b)).arg(m_buckets[b].size());
        }
        if (role == ViewTreeModel::NodeIdRole) return static_cast<uint>(kInvalidNode);
        return {};
    }

    const UiNode* n = m_arena->node(static_cast<uint32_t>(index.internalId()));
    if (!n) return {};
    switch (role) {
    case Qt::DisplayRole:             return n->displayTitle();
    case ViewTreeModel::NodeIdRole:   return static_cast<uint>(n->id);
    case ViewTreeModel::CategoryRole: return static_cast<int>(n->category());
    case ViewTreeModel::BadgeTextRole:return n->badgeText();
    case ViewTreeModel::DepthRole:    return 1;
    default:                          return {};
    }
}

} // namespace dl
