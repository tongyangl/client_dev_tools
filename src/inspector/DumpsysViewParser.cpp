#include "inspector/DumpsysViewParser.h"

#include <QRegularExpression>

#include <vector>

namespace dl {

namespace {

struct ActivityBlock {
    QString packageName;
    QString activityName;
    QStringList lines;
    bool resumed = false;
    bool hasVisibleHierarchy = false;
};

struct StackFrame {
    int indent = 0;
    uint32_t nodeId = kInvalidNode;
    int originX = 0;
    int originY = 0;
    bool visible = true;
};

} // namespace

bool DumpsysViewParser::parse(const QString& dumpsysTopOutput,
                              const QString& preferredPackage,
                              ViewTreeArena& arena,
                              QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("Dumpsys"));

    const QStringList allLines = dumpsysTopOutput.split(QLatin1Char('\n'));
    static const QRegularExpression actHeaderRe(
        QStringLiteral(R"(^\s*ACTIVITY\s+([a-zA-Z0-9_.-]+)/([a-zA-Z0-9_.$]+))"));

    QVector<ActivityBlock> blocks;
    ActivityBlock* current = nullptr;

    for (const QString& line : allLines) {
        const auto m = actHeaderRe.match(line);
        if (m.hasMatch()) {
            blocks.push_back(ActivityBlock{});
            current = &blocks.back();
            current->packageName = m.captured(1);
            current->activityName = m.captured(2);
            if (current->activityName.startsWith(QLatin1Char('.'))) {
                current->activityName = current->packageName + current->activityName;
            }
            continue;
        }
        if (!current) continue;
        current->lines.push_back(line);
        if (line.contains(QStringLiteral("mResumed=true")) ||
            line.contains(QStringLiteral("state=RESUMED"))) {
            current->resumed = true;
        }
        if (line.contains(QStringLiteral("View Hierarchy:"))) {
            current->hasVisibleHierarchy = true;
        }
    }

    if (blocks.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("dumpsys activity top 中未找到 ACTIVITY 块");
        return false;
    }

    int bestIdx = -1;
    int bestScore = -1;
    for (int i = 0; i < blocks.size(); ++i) {
        const auto& b = blocks[i];
        int score = 1;
        if (b.hasVisibleHierarchy) score += 10;
        if (!preferredPackage.isEmpty() && b.packageName == preferredPackage) score += 20;
        if (b.resumed) score += 40;
        // Tie goes to later block
        if (score >= bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }

    const ActivityBlock& chosen = blocks[bestIdx];
    arena.setPackageName(chosen.packageName);
    arena.setActivityName(chosen.activityName);

    // Find "View Hierarchy:" section
    int hierStart = -1;
    int hierIndent = -1;
    for (int i = 0; i < chosen.lines.size(); ++i) {
        const qsizetype pos = chosen.lines[i].indexOf(QStringLiteral("View Hierarchy:"));
        if (pos >= 0) {
            hierStart = i + 1;
            hierIndent = static_cast<int>(pos);
            break;
        }
    }
    if (hierStart < 0) {
        if (errorOut) *errorOut = QStringLiteral("选中的 Activity 块中不包含 View Hierarchy");
        return false;
    }

    // Standard View.toString() regex:
    // ClassName{memAddr V.E...... ... 0,0-1080,2400 #7f080012 app:id/foo alpha=0.5}
    static const QRegularExpression viewRe(QStringLiteral(
        R"(^(\s*)([A-Za-z0-9_.$]+)\{([0-9a-fA-F]+)\s+([VIG.])([A-Z.]{6,10})\s+[^\s]*\s+(-?\d+),(-?\d+)-(-?\d+),(-?\d+)(?:\s+#[0-9a-fA-F]+\s+([^\s}]+))?([^}]*)\})"));
    // Fallback for custom overridden toString() nodes (e.g. "CustomView{...}" or "MyWidget(...)")
    static const QRegularExpression customViewRe(QStringLiteral(
        R"(^(\s*)([A-Za-z0-9_.$]+)(?:\{|@|\())"));
    static const QRegularExpression alphaRe(QStringLiteral(R"(alpha=([0-9.]+))"));

    std::vector<StackFrame> stack;
    int maxRight = 0;
    int maxBottom = 0;

    for (int i = hierStart; i < chosen.lines.size(); ++i) {
        const QString& line = chosen.lines[i];
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;

        int indent = 0;
        while (indent < line.size() && line.at(indent) == QLatin1Char(' ')) {
            ++indent;
        }
        if (indent <= hierIndent) {
            break;
        }

        while (!stack.empty() && stack.back().indent >= indent) {
            stack.pop_back();
        }

        const uint32_t parentId = stack.empty() ? kInvalidNode : stack.back().nodeId;
        const int parentOriginX = stack.empty() ? 0 : stack.back().originX;
        const int parentOriginY = stack.empty() ? 0 : stack.back().originY;
        const bool parentVisible = stack.empty() ? true : stack.back().visible;

        const auto m = viewRe.match(line);
        if (m.hasMatch()) {
            UiNode node;
            node.packageName = chosen.packageName;
            node.className = m.captured(2);
            node.shortClass = UiNode::computeShortClass(node.className);
            node.memAddr = m.captured(3);

            const QChar visChar = m.captured(4).at(0);
            node.visibilityChar = (visChar == QLatin1Char('V') || visChar == QLatin1Char('I') ||
                                   visChar == QLatin1Char('G'))
                                      ? visChar
                                      : QLatin1Char('V');

            const QString flagStr = m.captured(5);
            const int relL = m.captured(6).toInt();
            const int relT = m.captured(7).toInt();
            const int relR = m.captured(8).toInt();
            const int relB = m.captured(9).toInt();
            const int absL = parentOriginX + relL;
            const int absT = parentOriginY + relT;
            const int absR = parentOriginX + relR;
            const int absB = parentOriginY + relB;
            if (absR > absL && absB > absT) {
                node.bounds = QRect(QPoint(absL, absT), QPoint(absR - 1, absB - 1));
                maxRight = std::max(maxRight, absR);
                maxBottom = std::max(maxBottom, absB);
            }

            node.resourceId = m.captured(10).trimmed();
            node.shortId = UiNode::computeShortId(node.resourceId);

            const QString rest = m.captured(11);
            const auto am = alphaRe.match(rest);
            if (am.hasMatch()) {
                node.alpha = am.captured(1).toFloat();
            }

            const bool selfVisible = parentVisible && (node.visibilityChar == QLatin1Char('V')) && (node.alpha > 0.001f);
            uint32_t flags = UiFlagNone;
            if (selfVisible && !node.bounds.isEmpty()) flags |= UiFlagVisible;
            if (flagStr.contains(QLatin1Char('E'))) flags |= UiFlagEnabled;
            if (flagStr.contains(QLatin1Char('F'))) flags |= UiFlagFocusable;
            if (flagStr.contains(QLatin1Char('C'))) flags |= UiFlagClickable;
            if (flagStr.contains(QLatin1Char('S'))) flags |= UiFlagSelected;
            node.flags = flags;

            const uint32_t id = arena.addNode(parentId, std::move(node));
            stack.push_back({indent, id, absL, absT, selfVisible});
        } else {
            const auto cm = customViewRe.match(line);
            if (cm.hasMatch()) {
                UiNode node;
                node.packageName = chosen.packageName;
                node.className = cm.captured(2);
                node.shortClass = UiNode::computeShortClass(node.className);
                node.extraInfo = trimmed;
                node.flags = parentVisible ? UiFlagVisible : UiFlagNone;
                const uint32_t id = arena.addNode(parentId, std::move(node));
                stack.push_back({indent, id, parentOriginX, parentOriginY, parentVisible});
            }
        }
    }

    if (maxRight > 0 && maxBottom > 0) {
        arena.setScreenSize(QSize(maxRight, maxBottom));
    }

    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Dumpsys View Hierarchy 未解析到任何控件节点");
        return false;
    }
    return true;
}

} // namespace dl
