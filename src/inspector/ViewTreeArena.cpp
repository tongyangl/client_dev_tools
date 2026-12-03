#include "inspector/ViewTreeArena.h"

#include <algorithm>

namespace dl {

void ViewTreeArena::clear() {
    m_nodes.clear();
    m_roots.clear();
    m_sourceEngine.clear();
    m_packageName.clear();
    m_activityName.clear();
    m_screenSize = {};
}

uint32_t ViewTreeArena::addNode(uint32_t parentId, UiNode node) {
    const uint32_t newId = static_cast<uint32_t>(m_nodes.size());
    node.id = newId;
    node.parent = parentId;
    node.firstChild = kInvalidNode;
    node.lastChild = kInvalidNode;
    node.nextSibling = kInvalidNode;
    node.childCount = 0;

    if (node.shortId.isEmpty() && !node.resourceId.isEmpty()) {
        node.shortId = UiNode::computeShortId(node.resourceId);
    }
    if (node.shortClass.isEmpty() && !node.className.isEmpty()) {
        node.shortClass = UiNode::computeShortClass(node.className);
    }

    if (parentId != kInvalidNode && parentId < m_nodes.size()) {
        node.depth = static_cast<uint16_t>(m_nodes[parentId].depth + 1);
        node.rowInParent = m_nodes[parentId].childCount;
    } else {
        node.parent = kInvalidNode;
        node.depth = 0;
        node.rowInParent = static_cast<uint32_t>(m_roots.size());
    }

    m_nodes.push_back(std::move(node));

    // Re-fetch parent reference after push_back to avoid invalidated references
    if (parentId != kInvalidNode && parentId < m_nodes.size()) {
        UiNode& parent = m_nodes[parentId];
        if (parent.firstChild == kInvalidNode) {
            parent.firstChild = newId;
            parent.lastChild = newId;
        } else {
            m_nodes[parent.lastChild].nextSibling = newId;
            parent.lastChild = newId;
        }
        ++parent.childCount;
    } else {
        m_roots.push_back(newId);
    }
    return newId;
}

const UiNode* ViewTreeArena::node(uint32_t id) const {
    if (id >= m_nodes.size()) return nullptr;
    return &m_nodes[id];
}

UiNode* ViewTreeArena::node(uint32_t id) {
    if (id >= m_nodes.size()) return nullptr;
    return &m_nodes[id];
}

uint32_t ViewTreeArena::childAt(uint32_t parentId, uint32_t row) const {
    if (parentId == kInvalidNode) {
        return row < m_roots.size() ? m_roots[row] : kInvalidNode;
    }
    if (parentId >= m_nodes.size()) return kInvalidNode;
    uint32_t cur = m_nodes[parentId].firstChild;
    uint32_t idx = 0;
    while (cur != kInvalidNode && idx < row) {
        cur = m_nodes[cur].nextSibling;
        ++idx;
    }
    return cur;
}

QVector<uint32_t> ViewTreeArena::childrenOf(uint32_t parentId) const {
    QVector<uint32_t> out;
    if (parentId == kInvalidNode) {
        out.reserve(static_cast<int>(m_roots.size()));
        for (uint32_t r : m_roots) out.push_back(r);
        return out;
    }
    if (parentId >= m_nodes.size()) return out;
    out.reserve(static_cast<int>(m_nodes[parentId].childCount));
    uint32_t cur = m_nodes[parentId].firstChild;
    while (cur != kInvalidNode) {
        out.push_back(cur);
        cur = m_nodes[cur].nextSibling;
    }
    return out;
}

QVector<uint32_t> ViewTreeArena::hitTestAll(const QPoint& devicePos) const {
    QVector<uint32_t> hits;
    for (const UiNode& n : m_nodes) {
        if (!n.isVisible() || n.bounds.isEmpty()) continue;
        if (n.bounds.contains(devicePos)) {
            hits.push_back(n.id);
        }
    }

    std::sort(hits.begin(), hits.end(), [this](uint32_t aId, uint32_t bId) {
        const UiNode& a = m_nodes[aId];
        const UiNode& b = m_nodes[bId];
        const int64_t areaA = static_cast<int64_t>(a.bounds.width()) * a.bounds.height();
        const int64_t areaB = static_cast<int64_t>(b.bounds.width()) * b.bounds.height();
        if (areaA != areaB) return areaA < areaB;
        if (a.depth != b.depth) return a.depth > b.depth;
        return a.id > b.id;
    });
    return hits;
}

uint32_t ViewTreeArena::hitTest(const QPoint& devicePos) const {
    const auto hits = hitTestAll(devicePos);
    return hits.isEmpty() ? kInvalidNode : hits.first();
}

QVector<uint32_t> ViewTreeArena::search(const QString& keyword,
                                        std::optional<ViewCategory> category,
                                        bool clickableOnly,
                                        bool visibleOnly) const {
    const QString kw = keyword.trimmed();
    QVector<uint32_t> matches;
    for (const UiNode& n : m_nodes) {
        if (visibleOnly && !n.isVisible()) continue;
        if (clickableOnly && !n.isClickable()) continue;
        if (category.has_value() && n.category() != *category) continue;
        if (!kw.isEmpty()) {
            const bool matched =
                n.resourceId.contains(kw, Qt::CaseInsensitive) ||
                n.shortId.contains(kw, Qt::CaseInsensitive) ||
                n.className.contains(kw, Qt::CaseInsensitive) ||
                n.shortClass.contains(kw, Qt::CaseInsensitive) ||
                n.text.contains(kw, Qt::CaseInsensitive) ||
                n.contentDesc.contains(kw, Qt::CaseInsensitive) ||
                n.memAddr.contains(kw, Qt::CaseInsensitive) ||
                n.ivarName.contains(kw, Qt::CaseInsensitive);
            if (!matched) continue;
        }
        matches.push_back(n.id);
    }
    return matches;
}

QString ViewTreeArena::escapeQuotes(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    out.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    return out;
}

QString ViewTreeArena::generateUiAutomatorLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->resourceId.isEmpty()) {
        return QStringLiteral("By.res(\"%1\")").arg(escapeQuotes(n->resourceId));
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("By.text(\"%1\")").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("By.desc(\"%1\")").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("By.clazz(\"%1\")").arg(escapeQuotes(n->className));
}

QString ViewTreeArena::generateEspressoLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->shortId.isEmpty()) {
        return QStringLiteral("onView(withId(R.id.%1))").arg(n->shortId);
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("onView(withText(\"%1\"))").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("onView(withContentDescription(\"%1\"))").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("onView(withClassName(endsWith(\"%1\")))")
        .arg(escapeQuotes(n->shortClass.isEmpty() ? n->className : n->shortClass));
}

QString ViewTreeArena::generateHypiumOnLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->resourceId.isEmpty()) {
        return QStringLiteral("ON.id('%1')").arg(escapeQuotes(n->resourceId));
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("ON.text('%1')").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("ON.description('%1')").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("ON.type('%1')").arg(escapeQuotes(n->className));
}

QString ViewTreeArena::generateHypiumByLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->resourceId.isEmpty()) {
        return QStringLiteral("BY.key('%1')").arg(escapeQuotes(n->resourceId));
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("BY.text('%1')").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("BY.description('%1')").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("BY.type('%1')").arg(escapeQuotes(n->className));
}

QString ViewTreeArena::generateXCUITestLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->resourceId.isEmpty()) {
        return QStringLiteral("app.descendants(matching: .any)[\"%1\"]").arg(escapeQuotes(n->resourceId));
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("app.staticTexts[\"%1\"]").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("app.descendants(matching: .any)[\"%1\"]").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("app.otherElements.matching(NSPredicate(format: \"elementType != nil\")) // %1")
        .arg(n->shortClass.isEmpty() ? n->className : n->shortClass);
}

QString ViewTreeArena::generateNSPredicateLocator(uint32_t nodeId) const {
    const UiNode* n = node(nodeId);
    if (!n) return {};
    if (!n->resourceId.isEmpty()) {
        return QStringLiteral("identifier == '%1'").arg(escapeQuotes(n->resourceId));
    }
    if (!n->text.isEmpty()) {
        return QStringLiteral("label == '%1'").arg(escapeQuotes(n->text));
    }
    if (!n->contentDesc.isEmpty()) {
        return QStringLiteral("label == '%1'").arg(escapeQuotes(n->contentDesc));
    }
    return QStringLiteral("type == '%1'").arg(escapeQuotes(n->className));
}

} // namespace dl
