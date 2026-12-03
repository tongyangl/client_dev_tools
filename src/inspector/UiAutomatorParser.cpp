#include "inspector/UiAutomatorParser.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

#include <vector>

namespace dl {

QRect UiAutomatorParser::parseBoundsString(const QString& boundsStr) {
    static const QRegularExpression re(QStringLiteral(R"(\[\s*(-?\d+)\s*,\s*(-?\d+)\s*\]\s*\[\s*(-?\d+)\s*,\s*(-?\d+)\s*\])"));
    const auto m = re.match(boundsStr);
    if (!m.hasMatch()) {
        return {};
    }
    const int l = m.captured(1).toInt();
    const int t = m.captured(2).toInt();
    const int r = m.captured(3).toInt();
    const int b = m.captured(4).toInt();
    if (r <= l || b <= t) {
        return {};
    }
    return QRect(QPoint(l, t), QPoint(r - 1, b - 1));
}

bool UiAutomatorParser::parse(const QByteArray& rawXml, ViewTreeArena& arena, QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("UIAutomator"));

    qsizetype start = rawXml.indexOf("<?xml");
    if (start < 0) {
        start = rawXml.indexOf("<hierarchy");
    }
    const qsizetype endTag = rawXml.lastIndexOf("</hierarchy>");
    if (start < 0 || endTag < start) {
        if (errorOut) *errorOut = QStringLiteral("UIAutomator 输出中未找到有效的 XML <hierarchy> 内容");
        return false;
    }

    const QByteArray cleanXml = rawXml.mid(start, endTag - start + 12);
    QXmlStreamReader reader(cleanXml);
    std::vector<uint32_t> parentStack;
    int maxRight = 0;
    int maxBottom = 0;

    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            if (reader.name() == QLatin1String("node")) {
                const auto attrs = reader.attributes();
                UiNode node;
                node.className = attrs.value(QLatin1String("class")).toString();
                node.shortClass = UiNode::computeShortClass(node.className);
                node.resourceId = attrs.value(QLatin1String("resource-id")).toString();
                node.shortId = UiNode::computeShortId(node.resourceId);
                node.text = attrs.value(QLatin1String("text")).toString();
                node.contentDesc = attrs.value(QLatin1String("content-desc")).toString();
                node.packageName = attrs.value(QLatin1String("package")).toString();
                node.bounds = parseBoundsString(attrs.value(QLatin1String("bounds")).toString());

                uint32_t flags = UiFlagNone;
                if (!node.bounds.isEmpty()) {
                    flags |= UiFlagVisible;
                    maxRight = std::max(maxRight, node.bounds.right() + 1);
                    maxBottom = std::max(maxBottom, node.bounds.bottom() + 1);
                }
                if (attrs.value(QLatin1String("clickable")) == QLatin1String("true")) flags |= UiFlagClickable;
                if (attrs.value(QLatin1String("enabled")) == QLatin1String("true")) flags |= UiFlagEnabled;
                if (attrs.value(QLatin1String("focusable")) == QLatin1String("true")) flags |= UiFlagFocusable;
                if (attrs.value(QLatin1String("selected")) == QLatin1String("true")) flags |= UiFlagSelected;
                if (attrs.value(QLatin1String("checked")) == QLatin1String("true")) flags |= UiFlagChecked;
                if (attrs.value(QLatin1String("scrollable")) == QLatin1String("true")) flags |= UiFlagScrollable;
                node.flags = flags;
                node.visibilityChar = (flags & UiFlagVisible) ? QLatin1Char('V') : QLatin1Char('G');

                if (arena.packageName().isEmpty() && !node.packageName.isEmpty()) {
                    arena.setPackageName(node.packageName);
                }

                const uint32_t parentId = parentStack.empty() ? kInvalidNode : parentStack.back();
                const uint32_t newId = arena.addNode(parentId, std::move(node));
                parentStack.push_back(newId);
            }
        } else if (token == QXmlStreamReader::EndElement) {
            if (reader.name() == QLatin1String("node") && !parentStack.empty()) {
                parentStack.pop_back();
            }
        }
    }

    if (reader.hasError() && arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("UIAutomator XML 解析失败: ") + reader.errorString();
        return false;
    }

    if (maxRight > 0 && maxBottom > 0) {
        arena.setScreenSize(QSize(maxRight, maxBottom));
    }

    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("UIAutomator 未解析到任何控件节点");
        return false;
    }
    return true;
}

} // namespace dl
