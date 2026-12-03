#pragma once

#include "inspector/UiNode.h"

#include <QPoint>
#include <QSize>
#include <QString>
#include <QVector>

#include <optional>
#include <vector>

namespace dl {

class ViewTreeArena {
public:
    void clear();
    void reserve(size_t count) { m_nodes.reserve(count); }

    uint32_t addNode(uint32_t parentId, UiNode node);

    bool isEmpty() const { return m_nodes.empty(); }
    size_t nodeCount() const { return m_nodes.size(); }

    const std::vector<UiNode>& nodes() const { return m_nodes; }
    std::vector<UiNode>& nodes() { return m_nodes; }
    const std::vector<uint32_t>& roots() const { return m_roots; }

    const UiNode* node(uint32_t id) const;
    UiNode* node(uint32_t id);
    uint32_t childAt(uint32_t parentId, uint32_t row) const;
    QVector<uint32_t> childrenOf(uint32_t parentId) const;

    QString sourceEngine() const { return m_sourceEngine; }
    void setSourceEngine(const QString& engine) { m_sourceEngine = engine; }

    QString packageName() const { return m_packageName; }
    void setPackageName(const QString& pkg) { m_packageName = pkg; }

    QString activityName() const { return m_activityName; }
    void setActivityName(const QString& act) { m_activityName = act; }

    QSize screenSize() const { return m_screenSize; }
    void setScreenSize(const QSize& size) { m_screenSize = size; }

    QVector<uint32_t> hitTestAll(const QPoint& devicePos) const;
    uint32_t hitTest(const QPoint& devicePos) const;

    QVector<uint32_t> search(const QString& keyword,
                             std::optional<ViewCategory> category = std::nullopt,
                             bool clickableOnly = false,
                             bool visibleOnly = false) const;

    // 6 automation locator generators
    QString generateUiAutomatorLocator(uint32_t nodeId) const;
    QString generateEspressoLocator(uint32_t nodeId) const;
    QString generateHypiumOnLocator(uint32_t nodeId) const;
    QString generateHypiumByLocator(uint32_t nodeId) const;
    QString generateXCUITestLocator(uint32_t nodeId) const;
    QString generateNSPredicateLocator(uint32_t nodeId) const;

private:
    static QString escapeQuotes(const QString& s);

    std::vector<UiNode> m_nodes;
    std::vector<uint32_t> m_roots;
    QString m_sourceEngine;
    QString m_packageName;
    QString m_activityName;
    QSize m_screenSize;
};

} // namespace dl
