#include "ui/ViewTreePanel.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTreeView>
#include <QVBoxLayout>

namespace dl {

ColorCodedTreeDelegate::ColorCodedTreeDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

QSize ColorCodedTreeDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    s.setHeight(24);
    return s;
}

void ColorCodedTreeDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                   const QModelIndex& index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const auto& c = ThemeManager::instance().colors();
    const bool selected = (option.state & QStyle::State_Selected);
    const bool hovered = (option.state & QStyle::State_MouseOver);

    QRect r = option.rect;
    if (selected) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.accent);
        painter->drawRoundedRect(r.adjusted(2, 1, -2, -1), 5, 5);
    } else if (hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.hoverBg);
        painter->drawRoundedRect(r.adjusted(2, 1, -2, -1), 5, 5);
    }

    // 4-color cyclic depth guide line (1.5px: blue / green / orange / purple)
    static const QColor kDepthColors[4] = {
        QColor(QStringLiteral("#0A84FF")),
        QColor(QStringLiteral("#30D158")),
        QColor(QStringLiteral("#FF9F0A")),
        QColor(QStringLiteral("#BF5AF2")),
    };
    const int depth = index.data(ViewTreeModel::DepthRole).toInt();
    if (depth > 0) {
        QColor lineCol = kDepthColors[depth % 4];
        lineCol.setAlpha(selected ? 220 : 140);
        painter->setPen(QPen(lineCol, 1.5));
        painter->drawLine(r.left() + 2, r.top() + 3, r.left() + 2, r.bottom() - 3);
    }

    int textX = r.left() + 8;
    const QString badge = index.data(ViewTreeModel::BadgeTextRole).toString();
    if (!badge.isEmpty()) {
        const auto cat = static_cast<ViewCategory>(index.data(ViewTreeModel::CategoryRole).toInt());
        QColor badgeBg(128, 128, 136, 48);
        QColor badgeFg = c.textSecondary;
        switch (cat) {
        case ViewCategory::Button:    badgeBg = QColor(10, 132, 255, 45); badgeFg = QColor(QStringLiteral("#0A84FF")); break;
        case ViewCategory::Image:     badgeBg = QColor(191, 90, 242, 45); badgeFg = QColor(QStringLiteral("#BF5AF2")); break;
        case ViewCategory::Text:      badgeBg = QColor(48, 209, 88, 45);  badgeFg = QColor(QStringLiteral("#30D158")); break;
        case ViewCategory::List:      badgeBg = QColor(255, 159, 10, 45); badgeFg = QColor(QStringLiteral("#FF9F0A")); break;
        case ViewCategory::Container: badgeBg = QColor(100, 210, 255, 38); badgeFg = QColor(QStringLiteral("#64D2FF")); break;
        default: break;
        }
        if (selected) {
            badgeBg = QColor(255, 255, 255, 55);
            badgeFg = Qt::white;
        }
        QRectF bRect(textX, r.top() + (r.height() - 15) * 0.5, 28, 15);
        painter->setPen(Qt::NoPen);
        painter->setBrush(badgeBg);
        painter->drawRoundedRect(bRect, 3, 3);
        QFont bf = option.font;
        bf.setPixelSize(9);
        bf.setWeight(QFont::Bold);
        painter->setFont(bf);
        painter->setPen(badgeFg);
        painter->drawText(bRect, Qt::AlignCenter, badge);
        textX += 33;
    }

    QFont tf = option.font;
    tf.setPixelSize(11);
    painter->setFont(tf);
    painter->setPen(selected ? Qt::white : c.textPrimary);
    const QString text = index.data(Qt::DisplayRole).toString();
    const QString elided = QFontMetrics(tf).elidedText(text, Qt::ElideRight, r.right() - textX - 4);
    painter->drawText(QRect(textX, r.top(), r.right() - textX - 4, r.height()),
                      Qt::AlignVCenter | Qt::AlignLeft, elided);

    painter->restore();
}

ViewTreePanel::ViewTreePanel(QWidget* parent) : QWidget(parent) {
    setMinimumWidth(180);
    setMaximumWidth(360);

    m_treeModel = new ViewTreeModel(this);
    m_proxy = new ViewTreeFilterProxy(this);
    m_proxy->setSourceModel(m_treeModel);
    m_groupModel = new ViewGroupModel(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 34px panel header
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("PanelHeader"));
    header->setFixedHeight(34);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(10, 0, 6, 0);
    hl->setSpacing(4);

    auto* title = new QLabel(QStringLiteral("View 树"), header);
    QFont tf = title->font();
    tf.setPixelSize(12);
    tf.setWeight(QFont::DemiBold);
    title->setFont(tf);
    hl->addWidget(title);
    hl->addStretch(1);

    m_treeModeBtn = new QPushButton(QStringLiteral("层级"), header);
    m_treeModeBtn->setProperty("role", QStringLiteral("chip"));
    m_treeModeBtn->setCheckable(true);
    m_treeModeBtn->setChecked(true);
    connect(m_treeModeBtn, &QPushButton::clicked, this, [this]() { updateMode(false); });

    m_groupModeBtn = new QPushButton(QStringLiteral("分组"), header);
    m_groupModeBtn->setProperty("role", QStringLiteral("chip"));
    m_groupModeBtn->setCheckable(true);
    connect(m_groupModeBtn, &QPushButton::clicked, this, [this]() { updateMode(true); });

    auto* hideBtn = new QPushButton(header);
    hideBtn->setProperty("role", QStringLiteral("iconToggle"));
    hideBtn->setFixedSize(24, 24);
    hideBtn->setToolTip(QStringLiteral("收起 View 树 (Cmd+2)"));
    connect(hideBtn, &QPushButton::clicked, this, &ViewTreePanel::hidePanelRequested);

    hl->addWidget(m_treeModeBtn);
    hl->addWidget(m_groupModeBtn);
    hl->addWidget(hideBtn);
    root->addWidget(header);

    // Filter area
    auto* filterBox = new QWidget(this);
    auto* fl = new QVBoxLayout(filterBox);
    fl->setContentsMargins(8, 6, 8, 6);
    fl->setSpacing(5);

    m_searchEdit = new QLineEdit(filterBox);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索 ID / 类名 / 文本…"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { applyFilters(); });
    fl->addWidget(m_searchEdit);

    auto* chipRow = new QHBoxLayout();
    chipRow->setSpacing(3);
    struct ChipSpec { const char* name; ViewCategory cat; };
    const ChipSpec chips[] = {
        {"BTN", ViewCategory::Button},
        {"TXT", ViewCategory::Text},
        {"IMG", ViewCategory::Image},
        {"LST", ViewCategory::List},
        {"LYT", ViewCategory::Container},
    };
    for (const auto& ch : chips) {
        auto* btn = new QPushButton(QString::fromLatin1(ch.name), filterBox);
        btn->setProperty("role", QStringLiteral("chip"));
        btn->setCheckable(true);
        connect(btn, &QPushButton::clicked, this, [this, btn, cat = ch.cat]() {
            if (btn->isChecked()) {
                for (auto* other : m_categoryChips) {
                    if (other != btn) other->setChecked(false);
                }
                m_activeCategory = cat;
            } else {
                m_activeCategory.reset();
            }
            applyFilters();
        });
        m_categoryChips.push_back(btn);
        chipRow->addWidget(btn);
    }
    chipRow->addStretch(1);
    fl->addLayout(chipRow);

    auto* checkRow = new QHBoxLayout();
    checkRow->setSpacing(8);
    m_visibleOnlyCheck = new QCheckBox(QStringLiteral("仅可见"), filterBox);
    m_clickableOnlyCheck = new QCheckBox(QStringLiteral("可点"), filterBox);
    m_statsLabel = new QLabel(QStringLiteral("0 节点"), filterBox);
    m_statsLabel->setProperty("muted", true);
    m_statsLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_statsLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(m_visibleOnlyCheck, &QCheckBox::toggled, this, [this]() { applyFilters(); });
    connect(m_clickableOnlyCheck, &QCheckBox::toggled, this, [this]() { applyFilters(); });
    checkRow->addWidget(m_visibleOnlyCheck);
    checkRow->addWidget(m_clickableOnlyCheck);
    checkRow->addWidget(m_statsLabel, 1);
    fl->addLayout(checkRow);
    root->addWidget(filterBox);

    // Tree view
    m_treeView = new QTreeView(this);
    m_treeView->setHeaderHidden(true);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setIndentation(14);
    m_treeView->setExpandsOnDoubleClick(true);
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_treeView->setItemDelegate(new ColorCodedTreeDelegate(m_treeView));
    m_treeView->setModel(m_proxy);
    root->addWidget(m_treeView, 1);

    connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex& current, const QModelIndex&) {
                if (m_syncingSelection || !current.isValid()) return;
                uint32_t nodeId = kInvalidNode;
                if (m_groupMode) {
                    nodeId = m_groupModel->nodeIdForIndex(current);
                } else {
                    nodeId = m_treeModel->nodeIdForIndex(m_proxy->mapToSource(current));
                }
                if (nodeId != kInvalidNode) {
                    emit nodeSelected(nodeId);
                }
            });

    connect(m_treeView, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex idx = m_treeView->indexAt(pos);
        if (!idx.isValid()) return;
        const uint32_t nodeId = m_groupMode
                                    ? m_groupModel->nodeIdForIndex(idx)
                                    : m_treeModel->nodeIdForIndex(m_proxy->mapToSource(idx));
        if (nodeId != kInvalidNode) {
            emit nodeContextMenuRequested(nodeId, m_treeView->viewport()->mapToGlobal(pos));
        }
    });

    // Bottom overlap hint bar
    m_overlapHint = new QLabel(QStringLiteral("Tab / Option+滚轮 穿透重叠控件"), this);
    m_overlapHint->setProperty("muted", true);
    m_overlapHint->setContentsMargins(10, 4, 10, 5);
    m_overlapHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    QFont hf = m_overlapHint->font();
    hf.setPixelSize(10);
    m_overlapHint->setFont(hf);
    root->addWidget(m_overlapHint);

    auto refreshIcons = [hideBtn]() {
        hideBtn->setIcon(IconFactory::make(IconId::ChevronLeft, ThemeManager::instance().colors().textSecondary, 14));
    };
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, refreshIcons);
    refreshIcons();
}

void ViewTreePanel::setArena(std::shared_ptr<ViewTreeArena> arena) {
    m_arena = std::move(arena);
    m_syncingSelection = true;
    m_treeModel->setArena(m_arena);
    m_groupModel->setArena(m_arena);
    if (!m_groupMode) {
        if (m_proxy->hasActiveFilter()) {
            m_treeView->expandAll();
        } else {
            m_treeView->expandToDepth(2);
        }
    } else {
        m_treeView->expandAll();
    }
    m_syncingSelection = false;
    updateStatsLabel();
}

void ViewTreePanel::selectNode(uint32_t nodeId) {
    if (m_syncingSelection || !m_arena) return;
    m_syncingSelection = true;
    QModelIndex viewIdx;
    if (m_groupMode) {
        viewIdx = m_groupModel->indexForNodeId(nodeId);
    } else {
        const QModelIndex srcIdx = m_treeModel->indexForNodeId(nodeId);
        if (srcIdx.isValid()) {
            viewIdx = m_proxy->mapFromSource(srcIdx);
        }
    }
    if (viewIdx.isValid()) {
        m_treeView->setCurrentIndex(viewIdx);
        m_treeView->scrollTo(viewIdx, QAbstractItemView::PositionAtCenter);
    }
    m_syncingSelection = false;
}

void ViewTreePanel::setFilterKeyword(const QString& keyword) {
    m_searchEdit->setText(keyword);
}

void ViewTreePanel::setOverlapHint(int index, int count) {
    if (count > 1) {
        m_overlapHint->setText(QStringLiteral("重叠层 %1/%2 · Tab / Option+滚轮 切换")
                                   .arg(index + 1).arg(count));
    } else {
        m_overlapHint->setText(QStringLiteral("Tab / Option+滚轮 穿透重叠控件"));
    }
}

void ViewTreePanel::updateMode(bool groupMode) {
    m_groupMode = groupMode;
    m_treeModeBtn->setChecked(!groupMode);
    m_groupModeBtn->setChecked(groupMode);

    m_syncingSelection = true;
    if (groupMode) {
        m_treeView->setModel(m_groupModel);
        m_treeView->expandAll();
    } else {
        m_treeView->setModel(m_proxy);
        if (m_proxy->hasActiveFilter()) m_treeView->expandAll();
        else m_treeView->expandToDepth(2);
    }
    connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex& current, const QModelIndex&) {
                if (m_syncingSelection || !current.isValid()) return;
                const uint32_t nodeId = m_groupMode
                                            ? m_groupModel->nodeIdForIndex(current)
                                            : m_treeModel->nodeIdForIndex(m_proxy->mapToSource(current));
                if (nodeId != kInvalidNode) emit nodeSelected(nodeId);
            });
    m_syncingSelection = false;
}

void ViewTreePanel::applyFilters() {
    m_proxy->setKeyword(m_searchEdit->text());
    m_proxy->setCategoryFilter(m_activeCategory);
    m_proxy->setClickableOnly(m_clickableOnlyCheck->isChecked());
    m_proxy->setVisibleOnly(m_visibleOnlyCheck->isChecked());
    if (!m_groupMode) {
        if (m_proxy->hasActiveFilter()) m_treeView->expandAll();
        else m_treeView->expandToDepth(2);
    }
    updateStatsLabel();
}

void ViewTreePanel::updateStatsLabel() {
    if (!m_arena) {
        m_statsLabel->setText(QStringLiteral("0 节点"));
        return;
    }
    const size_t total = m_arena->nodeCount();
    if (!m_proxy->hasActiveFilter()) {
        m_statsLabel->setText(QStringLiteral("%1 节点").arg(total));
    } else {
        const auto matched = m_arena->search(m_searchEdit->text(), m_activeCategory,
                                             m_clickableOnlyCheck->isChecked(),
                                             m_visibleOnlyCheck->isChecked());
        m_statsLabel->setText(QStringLiteral("%1 / %2").arg(matched.size()).arg(total));
    }
}

} // namespace dl
