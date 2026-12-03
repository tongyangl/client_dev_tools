#pragma once

#include <QChar>
#include <QRect>
#include <QString>

#include <cstdint>
#include <limits>

namespace dl {

inline constexpr uint32_t kInvalidNode = std::numeric_limits<uint32_t>::max();

enum UiNodeFlag : uint32_t {
    UiFlagNone = 0,
    UiFlagVisible = 1U << 0,
    UiFlagClickable = 1U << 1,
    UiFlagEnabled = 1U << 2,
    UiFlagFocusable = 1U << 3,
    UiFlagSelected = 1U << 4,
    UiFlagChecked = 1U << 5,
    UiFlagScrollable = 1U << 6,
};

enum class ViewCategory {
    Button = 0,
    Image = 1,
    Text = 2,
    List = 3,
    Container = 4,
    Other = 5,
};

struct Insets {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    bool isZero() const {
        return left == 0 && top == 0 && right == 0 && bottom == 0;
    }

    QString toDisplayString() const {
        return QStringLiteral("%1, %2, %3, %4").arg(left).arg(top).arg(right).arg(bottom);
    }
};

struct UiNode {
    uint32_t id = kInvalidNode;
    uint32_t parent = kInvalidNode;
    uint32_t firstChild = kInvalidNode;
    uint32_t lastChild = kInvalidNode;
    uint32_t nextSibling = kInvalidNode;
    uint16_t depth = 0;
    uint32_t rowInParent = 0;
    uint32_t childCount = 0;

    QRect bounds; // physical pixels (closed QRect: QPoint(l, t), QPoint(r-1, b-1))
    uint32_t flags = UiFlagVisible | UiFlagEnabled;
    QChar visibilityChar = QLatin1Char('V'); // V / I / G

    QString resourceId;
    QString shortId;
    QString className;
    QString shortClass;
    QString text;
    QString contentDesc;
    QString packageName;

    int viewType = 0; // 0=Normal, 1=Text, 2=Image
    QString memAddr;
    uint64_t lookinViewOid = 0;
    uint64_t lookinLayerOid = 0;
    QString hostViewController;
    QString ivarName;

    QString textColor;
    QString backgroundColor;
    QString drawableTag;
    float textSizeSp = -1.0f;
    float alpha = 1.0f;

    Insets padding;
    Insets margin;
    QString extraInfo;

    bool isVisible() const { return (flags & UiFlagVisible) != 0; }
    bool isClickable() const { return (flags & UiFlagClickable) != 0; }
    bool isEnabled() const { return (flags & UiFlagEnabled) != 0; }
    bool isFocusable() const { return (flags & UiFlagFocusable) != 0; }
    bool isSelected() const { return (flags & UiFlagSelected) != 0; }
    bool isChecked() const { return (flags & UiFlagChecked) != 0; }
    bool isScrollable() const { return (flags & UiFlagScrollable) != 0; }

    bool isTextWidget() const {
        if (viewType == 1 || !text.isEmpty() || !textColor.isEmpty() || textSizeSp > 0.0f) {
            return true;
        }
        const QString lc = shortClass.toLower();
        return lc.contains(QStringLiteral("text")) ||
               lc.contains(QStringLiteral("label")) ||
               lc.contains(QStringLiteral("button")) ||
               lc.contains(QStringLiteral("edit")) ||
               lc.contains(QStringLiteral("input"));
    }

    ViewCategory category() const {
        const QString lc = shortClass.toLower();
        // Priority: Button > Image > Text > List > Container > Other
        if (lc.contains(QStringLiteral("button")) || lc.contains(QStringLiteral("checkbox")) ||
            lc.contains(QStringLiteral("radio")) || lc.contains(QStringLiteral("switch")) ||
            lc.contains(QStringLiteral("toggle")) || lc.contains(QStringLiteral("chip"))) {
            return ViewCategory::Button;
        }
        if (viewType == 2 || lc.contains(QStringLiteral("image")) || lc.contains(QStringLiteral("icon")) ||
            lc.contains(QStringLiteral("avatar")) || lc.contains(QStringLiteral("symbol")) ||
            !drawableTag.isEmpty()) {
            return ViewCategory::Image;
        }
        if (viewType == 1 || lc.contains(QStringLiteral("text")) || lc.contains(QStringLiteral("label")) ||
            lc.contains(QStringLiteral("edit")) || lc.contains(QStringLiteral("input"))) {
            return ViewCategory::Text;
        }
        if (lc.contains(QStringLiteral("recycler")) || lc.contains(QStringLiteral("list")) ||
            lc.contains(QStringLiteral("table")) || lc.contains(QStringLiteral("collection")) ||
            lc.contains(QStringLiteral("scroll")) || lc.contains(QStringLiteral("pager")) ||
            lc.contains(QStringLiteral("grid")) || isScrollable()) {
            return ViewCategory::List;
        }
        if (childCount > 0 || lc.contains(QStringLiteral("layout")) || lc.contains(QStringLiteral("group")) ||
            lc.contains(QStringLiteral("container")) || lc.contains(QStringLiteral("stack")) ||
            lc.contains(QStringLiteral("row")) || lc.contains(QStringLiteral("column")) ||
            lc.contains(QStringLiteral("flex")) || lc.contains(QStringLiteral("window")) ||
            lc == QStringLiteral("uiview") || lc == QStringLiteral("view")) {
            return ViewCategory::Container;
        }
        return ViewCategory::Other;
    }

    QString badgeText() const {
        switch (category()) {
        case ViewCategory::Button:    return QStringLiteral("BTN");
        case ViewCategory::Image:     return QStringLiteral("IMG");
        case ViewCategory::Text:      return QStringLiteral("TXT");
        case ViewCategory::List:      return QStringLiteral("LST");
        case ViewCategory::Container: return QStringLiteral("LYT");
        case ViewCategory::Other:     return QStringLiteral("VIEW");
        }
        return QStringLiteral("VIEW");
    }

    QString displayTitle() const {
        QString title = shortClass.isEmpty() ? className : shortClass;
        if (title.isEmpty()) {
            title = QStringLiteral("View");
        }
        if (!shortId.isEmpty()) {
            title += QStringLiteral(" #") + shortId;
        }
        if (!text.isEmpty()) {
            QString snippet = text;
            snippet.replace(QLatin1Char('\n'), QLatin1Char(' '));
            if (snippet.size() > 28) {
                snippet = snippet.left(28) + QStringLiteral("...");
            }
            title += QStringLiteral(" \"") + snippet + QLatin1Char('"');
        } else if (!contentDesc.isEmpty()) {
            QString snippet = contentDesc;
            if (snippet.size() > 24) {
                snippet = snippet.left(24) + QStringLiteral("...");
            }
            title += QStringLiteral(" [") + snippet + QLatin1Char(']');
        }
        return title;
    }

    static QString computeShortId(const QString& resId) {
        if (resId.isEmpty()) return {};
        const qsizetype slash = resId.lastIndexOf(QLatin1Char('/'));
        if (slash >= 0 && slash + 1 < resId.size()) {
            return resId.mid(slash + 1);
        }
        return resId;
    }

    static QString computeShortClass(const QString& cls) {
        if (cls.isEmpty()) return {};
        const qsizetype dot = cls.lastIndexOf(QLatin1Char('.'));
        if (dot >= 0 && dot + 1 < cls.size()) {
            return cls.mid(dot + 1);
        }
        return cls;
    }
};

} // namespace dl
