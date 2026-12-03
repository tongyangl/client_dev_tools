#include "hdc/HarmonyUitestParser.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dl {

namespace {

bool jsonToBool(const QJsonValue& v, bool def = false) {
    if (v.isBool()) return v.toBool();
    if (v.isString()) {
        const QString s = v.toString().trimmed().toLower();
        if (s == QStringLiteral("true") || s == QStringLiteral("1")) return true;
        if (s == QStringLiteral("false") || s == QStringLiteral("0")) return false;
    }
    if (v.isDouble()) return v.toInt() != 0;
    return def;
}

QString pickAttrString(const QJsonObject& attrs, const QJsonObject& nodeObj,
                       std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        const QLatin1String lk(k);
        if (attrs.contains(lk) && !attrs.value(lk).toString().isEmpty()) {
            return attrs.value(lk).toString();
        }
        if (nodeObj.contains(lk) && !nodeObj.value(lk).toString().isEmpty()) {
            return nodeObj.value(lk).toString();
        }
    }
    return {};
}

bool pickAttrBool(const QJsonObject& attrs, const QJsonObject& nodeObj,
                  std::initializer_list<const char*> keys, bool def = false) {
    for (const char* k : keys) {
        const QLatin1String lk(k);
        if (attrs.contains(lk)) return jsonToBool(attrs.value(lk), def);
        if (nodeObj.contains(lk)) return jsonToBool(nodeObj.value(lk), def);
    }
    return def;
}

void parseUitestNodeRecursive(const QJsonObject& obj, uint32_t parentId,
                              ViewTreeArena& arena, int& maxRight, int& maxBottom) {
    const QJsonObject attrs = obj.value(QStringLiteral("attributes")).toObject();

    UiNode node;
    node.resourceId = pickAttrString(attrs, obj, {"id", "key", "inspectorId"});
    node.shortId = UiNode::computeShortId(node.resourceId);
    node.className = pickAttrString(attrs, obj, {"type", "class", "componentName"});
    if (node.className.isEmpty()) node.className = QStringLiteral("ArkUINode");
    node.shortClass = UiNode::computeShortClass(node.className);
    node.text = pickAttrString(attrs, obj, {"text", "content"});
    node.contentDesc = pickAttrString(attrs, obj, {"description", "hint", "accessibilityText"});
    node.packageName = pickAttrString(attrs, obj, {"bundleName", "package"});

    const QString pagePath = pickAttrString(attrs, obj, {"pagePath", "pageUrl"});
    if (!pagePath.isEmpty()) {
        node.extraInfo = QStringLiteral("pagePath=") + pagePath;
        if (arena.activityName().isEmpty()) {
            arena.setActivityName(pagePath);
        }
    }
    if (arena.packageName().isEmpty() && !node.packageName.isEmpty()) {
        arena.setPackageName(node.packageName);
    }

    const QString boundsStr = pickAttrString(attrs, obj, {"bounds", "origBounds"});
    node.bounds = HarmonyUitestParser::parseBounds(boundsStr);
    if (!node.bounds.isEmpty()) {
        maxRight = std::max(maxRight, node.bounds.right() + 1);
        maxBottom = std::max(maxBottom, node.bounds.bottom() + 1);
    }

    const bool visible = pickAttrBool(attrs, obj, {"visible"}, true) && !node.bounds.isEmpty();
    uint32_t flags = UiFlagNone;
    if (visible) flags |= UiFlagVisible;
    if (pickAttrBool(attrs, obj, {"clickable"}, false)) flags |= UiFlagClickable;
    if (pickAttrBool(attrs, obj, {"enabled"}, true)) flags |= UiFlagEnabled;
    if (pickAttrBool(attrs, obj, {"focusable", "focused"}, false)) flags |= UiFlagFocusable;
    if (pickAttrBool(attrs, obj, {"selected"}, false)) flags |= UiFlagSelected;
    if (pickAttrBool(attrs, obj, {"checked"}, false)) flags |= UiFlagChecked;
    if (pickAttrBool(attrs, obj, {"scrollable"}, false)) flags |= UiFlagScrollable;
    node.flags = flags;
    node.visibilityChar = visible ? QLatin1Char('V') : QLatin1Char('G');

    const uint32_t id = arena.addNode(parentId, std::move(node));

    const QJsonArray children = obj.value(QStringLiteral("children")).toArray();
    for (const QJsonValue& child : children) {
        if (child.isObject()) {
            parseUitestNodeRecursive(child.toObject(), id, arena, maxRight, maxBottom);
        }
    }
}

} // namespace

QRect HarmonyUitestParser::parseBounds(const QString& boundsStr) {
    static const QRegularExpression bracketRe(
        QStringLiteral(R"(\[\s*(-?\d+)\s*,\s*(-?\d+)\s*\]\s*\[\s*(-?\d+)\s*,\s*(-?\d+)\s*\])"));
    auto m = bracketRe.match(boundsStr);
    if (m.hasMatch()) {
        const int l = m.captured(1).toInt();
        const int t = m.captured(2).toInt();
        const int r = m.captured(3).toInt();
        const int b = m.captured(4).toInt();
        if (r > l && b > t) {
            return QRect(QPoint(l, t), QPoint(r - 1, b - 1));
        }
        return {};
    }

    static const QRegularExpression csvRe(
        QStringLiteral(R"(^\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*$)"));
    m = csvRe.match(boundsStr);
    if (m.hasMatch()) {
        const int l = m.captured(1).toInt();
        const int t = m.captured(2).toInt();
        const int r = m.captured(3).toInt();
        const int b = m.captured(4).toInt();
        if (r > l && b > t) {
            return QRect(QPoint(l, t), QPoint(r - 1, b - 1));
        }
    }
    return {};
}

int HarmonyUitestParser::extractFocusedWindowId(const QString& windowManagerDump) {
    static const QRegularExpression focusRe(
        QStringLiteral(R"(Focus\s+window\s*[:=]\s*(\d+))"), QRegularExpression::CaseInsensitiveOption);
    const auto m = focusRe.match(windowManagerDump);
    if (m.hasMatch()) {
        return m.captured(1).toInt();
    }
    return -1;
}

bool HarmonyUitestParser::parseUitestJson(const QByteArray& rawJson, ViewTreeArena& arena, QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("UITest"));

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson.trimmed(), &pe);
    if (pe.error != QJsonParseError::NoError || (!doc.isObject() && !doc.isArray())) {
        if (errorOut) *errorOut = QStringLiteral("UITest JSON 解析失败: ") + pe.errorString();
        return false;
    }

    int maxRight = 0;
    int maxBottom = 0;
    if (doc.isObject()) {
        parseUitestNodeRecursive(doc.object(), kInvalidNode, arena, maxRight, maxBottom);
    } else {
        for (const QJsonValue& v : doc.array()) {
            if (v.isObject()) {
                parseUitestNodeRecursive(v.toObject(), kInvalidNode, arena, maxRight, maxBottom);
            }
        }
    }

    if (maxRight > 0 && maxBottom > 0) {
        arena.setScreenSize(QSize(maxRight, maxBottom));
    }

    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("UITest JSON 中未解析到任何组件节点");
        return false;
    }
    return true;
}

bool HarmonyUitestParser::parseHidumperElement(const QString& rawText, ViewTreeArena& arena, QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("ArkUI Hidumper"));

    const QStringList lines = rawText.split(QLatin1Char('\n'));

    // Example line: "  |-> Column childSize:2 [id:12]" or "|-> Text(id:15)"
    static const QRegularExpression nodeRe(
        QStringLiteral(R"(^([\s|]*)\|->\s*([A-Za-z0-9_.$]+)(.*)$)"));
    static const QRegularExpression rectTRe(
        QStringLiteral(R"((FrameRect|PaintRect|ScreenRect|GlobalOffset)?\s*[:=]?\s*RectT\s*\(\s*(-?\d+(?:\.\d+)?)\s*,\s*(-?\d+(?:\.\d+)?)\s*\)\s*-\s*\[\s*(-?\d+(?:\.\d+)?)\s*x\s*(-?\d+(?:\.\d+)?)\s*\])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression idRe(
        QStringLiteral(R"((?:InspectorId|Key)\s*[:=]\s*["']?([^"',\s\]]+)["']?)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression contentRe(
        QStringLiteral(R"((?:Content|Text)\s*[:=]\s*["']([^"']*)["'])"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression fontColorRe(
        QStringLiteral(R"(FontColor\s*[:=]\s*(#[0-9A-Fa-f]{6,8}))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bgColorRe(
        QStringLiteral(R"(BackgroundColor\s*[:=]\s*(#[0-9A-Fa-f]{6,8}))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression fontSizeRe(
        QStringLiteral(R"(FontSize\s*[:=]\s*([0-9]+(?:\.[0-9]+)?))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression opacityRe(
        QStringLiteral(R"(Opacity\s*[:=]\s*([0-9]+(?:\.[0-9]+)?))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression visibleRe(
        QStringLiteral(R"(Visible\s*[:=]\s*(true|false|0|1))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression clickableRe(
        QStringLiteral(R"(Clickable\s*[:=]\s*(true|false|0|1))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pageUrlRe(
        QStringLiteral(R"(pageUrl\s*[:=]\s*["']?([^"',\s\]]+)["']?)"), QRegularExpression::CaseInsensitiveOption);

    struct StackItem {
        int indent = 0;
        uint32_t nodeId = kInvalidNode;
        int originX = 0;
        int originY = 0;
        bool visible = true;
    };

    std::vector<StackItem> stack;
    int maxRight = 0;
    int maxBottom = 0;

    auto applyAttributesToNode = [&](UiNode& node, StackItem& frame, const QString& text,
                                     int parentOriginX, int parentOriginY, bool parentVisible) {
        const auto im = idRe.match(text);
        if (im.hasMatch() && node.resourceId.isEmpty()) {
            node.resourceId = im.captured(1);
            node.shortId = UiNode::computeShortId(node.resourceId);
        }
        const auto cm = contentRe.match(text);
        if (cm.hasMatch()) {
            node.text = cm.captured(1);
        }
        const auto fcm = fontColorRe.match(text);
        if (fcm.hasMatch()) node.textColor = fcm.captured(1).toUpper();
        const auto bcm = bgColorRe.match(text);
        if (bcm.hasMatch()) node.backgroundColor = bcm.captured(1).toUpper();
        const auto fsm = fontSizeRe.match(text);
        if (fsm.hasMatch()) node.textSizeSp = fsm.captured(1).toFloat();
        const auto om = opacityRe.match(text);
        if (om.hasMatch()) node.alpha = om.captured(1).toFloat();

        const auto pm = pageUrlRe.match(text);
        if (pm.hasMatch()) {
            node.extraInfo = QStringLiteral("pageUrl=") + pm.captured(1);
            if (arena.activityName().isEmpty()) {
                arena.setActivityName(pm.captured(1));
            }
        }

        const auto vm = visibleRe.match(text);
        if (vm.hasMatch()) {
            const QString v = vm.captured(1).toLower();
            const bool selfVis = (v == QStringLiteral("true") || v == QStringLiteral("1"));
            frame.visible = parentVisible && selfVis && (node.alpha > 0.001f);
            node.visibilityChar = selfVis ? QLatin1Char('V') : QLatin1Char('G');
            if (frame.visible && !node.bounds.isEmpty()) node.flags |= UiFlagVisible;
            else node.flags &= ~UiFlagVisible;
        }

        const auto clm = clickableRe.match(text);
        if (clm.hasMatch()) {
            const QString v = clm.captured(1).toLower();
            if (v == QStringLiteral("true") || v == QStringLiteral("1")) node.flags |= UiFlagClickable;
        }

        auto it = rectTRe.globalMatch(text);
        while (it.hasNext()) {
            const auto rm = it.next();
            const QString kind = rm.captured(1).toLower();
            const int rx = static_cast<int>(std::lround(rm.captured(2).toDouble()));
            const int ry = static_cast<int>(std::lround(rm.captured(3).toDouble()));
            const int rw = static_cast<int>(std::lround(rm.captured(4).toDouble()));
            const int rh = static_cast<int>(std::lround(rm.captured(5).toDouble()));
            const bool isAbsolute = (kind == QStringLiteral("screenrect") || kind == QStringLiteral("globaloffset"));
            const int absL = isAbsolute ? rx : (parentOriginX + rx);
            const int absT = isAbsolute ? ry : (parentOriginY + ry);
            if (rw > 0 && rh > 0) {
                node.bounds = QRect(QPoint(absL, absT), QPoint(absL + rw - 1, absT + rh - 1));
                frame.originX = absL;
                frame.originY = absT;
                maxRight = std::max(maxRight, absL + rw);
                maxBottom = std::max(maxBottom, absT + rh);
                if (frame.visible) node.flags |= UiFlagVisible;
            }
        }
    };

    for (const QString& line : lines) {
        const auto nm = nodeRe.match(line);
        if (nm.hasMatch()) {
            const int indent = nm.captured(1).size();
            while (!stack.empty() && stack.back().indent >= indent) {
                stack.pop_back();
            }
            const uint32_t parentId = stack.empty() ? kInvalidNode : stack.back().nodeId;
            const int pOrigX = stack.empty() ? 0 : stack.back().originX;
            const int pOrigY = stack.empty() ? 0 : stack.back().originY;
            const bool pVis = stack.empty() ? true : stack.back().visible;

            UiNode node;
            node.className = nm.captured(2);
            node.shortClass = UiNode::computeShortClass(node.className);
            node.flags = pVis ? (UiFlagVisible | UiFlagEnabled) : UiFlagEnabled;
            node.visibilityChar = pVis ? QLatin1Char('V') : QLatin1Char('G');

            const uint32_t id = arena.addNode(parentId, std::move(node));
            StackItem item{indent, id, pOrigX, pOrigY, pVis};
            if (UiNode* added = arena.node(id)) {
                applyAttributesToNode(*added, item, nm.captured(3), pOrigX, pOrigY, pVis);
            }
            stack.push_back(item);
        } else if (!stack.empty()) {
            const int pOrigX = stack.size() >= 2 ? stack[stack.size() - 2].originX : 0;
            const int pOrigY = stack.size() >= 2 ? stack[stack.size() - 2].originY : 0;
            const bool pVis = stack.size() >= 2 ? stack[stack.size() - 2].visible : true;
            if (UiNode* cur = arena.node(stack.back().nodeId)) {
                applyAttributesToNode(*cur, stack.back(), line, pOrigX, pOrigY, pVis);
            }
        }
    }

    if (maxRight > 0 && maxBottom > 0) {
        arena.setScreenSize(QSize(maxRight, maxBottom));
    }
    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("ArkUI Hidumper 未解析到任何元素节点");
        return false;
    }
    return true;
}

} // namespace dl
