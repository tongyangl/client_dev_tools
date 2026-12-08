#include "ui/PropertyPanel.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>

namespace dl {

namespace {

QIcon makeColorSwatchIcon(const QString& hexStr) {
    QColor col(hexStr);
    if (!col.isValid()) return {};
    QPixmap pm(24, 24);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(128, 128, 128, 120), 0.8));
    p.setBrush(col);
    p.drawRoundedRect(QRectF(0.5, 0.5, 11, 11), 2.5, 2.5);
    return QIcon(pm);
}

} // namespace

PropertyPanel::PropertyPanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("PropertyPane"));
    setMinimumWidth(240);
    setMaximumWidth(400);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 36px panel header
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("PanelHeader"));
    header->setFixedHeight(36);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(10, 0, 6, 0);
    hl->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("属性检查器"), header);
    QFont tf = title->font();
    tf.setPixelSize(12);
    tf.setWeight(QFont::DemiBold);
    title->setFont(tf);
    hl->addWidget(title);
    hl->addStretch(1);

    m_engineBadge = new QLabel(header);
    m_engineBadge->setVisible(false);
    m_engineBadge->setStyleSheet(QStringLiteral(
        "background: rgba(48,209,88,0.16); color: #248A3D; "
        "border-radius: 9px; padding: 2px 8px; font-size: 10px; font-weight: 600;"));
    hl->addWidget(m_engineBadge);

    auto* hideBtn = new QPushButton(header);
    hideBtn->setProperty("role", QStringLiteral("iconToggle"));
    hideBtn->setFixedSize(24, 24);
    hideBtn->setToolTip(QStringLiteral("收起属性面板 (Cmd+3)"));
    connect(hideBtn, &QPushButton::clicked, this, &PropertyPanel::hidePanelRequested);
    hl->addWidget(hideBtn);
    root->addWidget(header);

    // Amber engine fallback banner
    m_engineNotice = new QLabel(this);
    m_engineNotice->setWordWrap(true);
    m_engineNotice->setVisible(false);
    m_engineNotice->setStyleSheet(QStringLiteral(
        "background: rgba(255,159,10,0.16); color: #FF9F0A; "
        "border-bottom: 1px solid rgba(255,159,10,0.35); padding: 6px 10px; font-size: 11px;"));
    root->addWidget(m_engineNotice);

    // Scrollable body
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* body = new QWidget(scroll);
    auto* bl = new QVBoxLayout(body);
    bl->setContentsMargins(10, 10, 10, 10);
    bl->setSpacing(8);

    // Selected node summary card
    auto* sumCard = new QFrame(body);
    sumCard->setProperty("card", true);
    auto* scl = new QVBoxLayout(sumCard);
    scl->setContentsMargins(10, 9, 10, 9);
    scl->setSpacing(8);

    auto* sumRow = new QHBoxLayout();
    auto* sumText = new QVBoxLayout();
    sumText->setSpacing(2);
    m_summaryClass = new QLabel(QStringLiteral("未选中控件"), sumCard);
    QFont scf = m_summaryClass->font();
    scf.setPixelSize(13);
    scf.setWeight(QFont::DemiBold);
    m_summaryClass->setFont(scf);
    m_summaryClass->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    m_summaryId = new QLabel(QStringLiteral("点击画布或 View 树节点查看属性"), sumCard);
    m_summaryId->setProperty("muted", true);
    m_summaryId->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    QFont sidf = m_summaryId->font();
    sidf.setPixelSize(11);
    m_summaryId->setFont(sidf);

    sumText->addWidget(m_summaryClass);
    sumText->addWidget(m_summaryId);
    sumRow->addLayout(sumText, 1);

    m_copyIdBtn = new QPushButton(QStringLiteral("复制 ID"), sumCard);
    m_copyIdBtn->setProperty("role", QStringLiteral("accentSoft"));
    m_copyIdBtn->setEnabled(false);
    connect(m_copyIdBtn, &QPushButton::clicked, this, [this]() {
        if (!m_arena) return;
        if (const UiNode* n = m_arena->node(m_selectedNodeId)) {
            const QString val = !n->resourceId.isEmpty() ? n->resourceId : n->className;
            QApplication::clipboard()->setText(val);
            emit statusFeedback(QStringLiteral("已复制: ") + val);
        }
    });
    sumRow->addWidget(m_copyIdBtn);
    scl->addLayout(sumRow);

    // Platform locator copy buttons (2)
    auto* locRow = new QHBoxLayout();
    locRow->setSpacing(6);
    m_locatorBtn1 = new QPushButton(QStringLiteral("UiAutomator"), sumCard);
    m_locatorBtn2 = new QPushButton(QStringLiteral("Espresso"), sumCard);
    m_locatorBtn1->setEnabled(false);
    m_locatorBtn2->setEnabled(false);
    connect(m_locatorBtn1, &QPushButton::clicked, this, [this]() {
        if (!m_arena || m_selectedNodeId == kInvalidNode) return;
        QString code;
        switch (m_device.platform) {
        case DevicePlatform::Android:     code = m_arena->generateUiAutomatorLocator(m_selectedNodeId); break;
        case DevicePlatform::HarmonyNext: code = m_arena->generateHypiumOnLocator(m_selectedNodeId); break;
        case DevicePlatform::iOS:         code = m_arena->generateXCUITestLocator(m_selectedNodeId); break;
        }
        if (!code.isEmpty()) {
            QApplication::clipboard()->setText(code);
            emit statusFeedback(QStringLiteral("已复制定位代码: ") + code);
        }
    });
    connect(m_locatorBtn2, &QPushButton::clicked, this, [this]() {
        if (!m_arena || m_selectedNodeId == kInvalidNode) return;
        QString code;
        switch (m_device.platform) {
        case DevicePlatform::Android:     code = m_arena->generateEspressoLocator(m_selectedNodeId); break;
        case DevicePlatform::HarmonyNext: code = m_arena->generateHypiumByLocator(m_selectedNodeId); break;
        case DevicePlatform::iOS:         code = m_arena->generateNSPredicateLocator(m_selectedNodeId); break;
        }
        if (!code.isEmpty()) {
            QApplication::clipboard()->setText(code);
            emit statusFeedback(QStringLiteral("已复制定位代码: ") + code);
        }
    });
    locRow->addWidget(m_locatorBtn1, 1);
    locRow->addWidget(m_locatorBtn2, 1);
    scl->addLayout(locRow);
    bl->addWidget(sumCard);

    // BoxModelWidget (3x3 magnifier + box model)
    m_boxModel = new BoxModelWidget(body);
    bl->addWidget(m_boxModel);

    // Gridless 2-column property table
    m_table = new QTableWidget(0, 2, body);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(22);
    m_table->horizontalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 88);
    m_table->setMinimumHeight(210);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (auto* item = m_table->item(row, 1)) {
            QApplication::clipboard()->setText(item->text());
            emit statusFeedback(QStringLiteral("已复制属性值: ") + item->text());
        }
    });
    bl->addWidget(m_table, 1);

    // Runtime edit panel
    m_runtimeEdit = new RuntimeEditPanel(body);
    bl->addWidget(m_runtimeEdit);

    scroll->setWidget(body);
    root->addWidget(scroll, 1);

    auto refreshIcons = [hideBtn]() {
        hideBtn->setIcon(IconFactory::make(IconId::ChevronRight, ThemeManager::instance().colors().textSecondary, 14));
    };
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, refreshIcons);
    refreshIcons();
}

void PropertyPanel::setDevice(const DeviceInfo& device) {
    m_device = device;
    const auto cap = device.capabilities();
    m_locatorBtn1->setText(cap.primaryLocatorLabel);
    m_locatorBtn2->setText(cap.secondaryLocatorLabel);
}

void PropertyPanel::setArena(std::shared_ptr<ViewTreeArena> arena) {
    m_arena = std::move(arena);
    m_selectedNodeId = kInvalidNode;
    const QString eng = m_arena ? m_arena->sourceEngine() : QString();
    m_engineBadge->setText(eng);
    m_engineBadge->setVisible(!eng.isEmpty());
    m_table->setRowCount(0);
    m_boxModel->setNode(nullptr, m_device.densityScale(), m_device.capabilities().densityUnit);
    m_runtimeEdit->clear();
    m_summaryClass->setText(QStringLiteral("未选中控件"));
    m_summaryId->setText(m_arena ? QStringLiteral("共 %1 个节点").arg(m_arena->nodeCount()) : QString());
    m_copyIdBtn->setEnabled(false);
    m_locatorBtn1->setEnabled(false);
    m_locatorBtn2->setEnabled(false);
}

void PropertyPanel::setSelectedNode(uint32_t nodeId) {
    m_selectedNodeId = nodeId;
    if (!m_arena) return;
    const UiNode* n = m_arena->node(nodeId);
    if (!n) return;

    m_summaryClass->setText(n->shortClass.isEmpty() ? n->className : n->shortClass);
    m_summaryId->setText(!n->resourceId.isEmpty() ? n->resourceId : n->className);
    m_copyIdBtn->setEnabled(true);
    m_locatorBtn1->setEnabled(true);
    m_locatorBtn2->setEnabled(true);

    const auto cap = m_device.capabilities();
    m_boxModel->setNode(n, m_device.densityScale(), cap.densityUnit);
    populateProperties(*n);
    m_runtimeEdit->setTarget(m_device.platform, m_arena->sourceEngine(), n);
}

void PropertyPanel::setPixelSample(const QPoint& devicePos, const QColor& color, const QImage& patch3x3) {
    m_boxModel->setPixelSample(devicePos, color, patch3x3);
}

void PropertyPanel::setEngineFallbackNotice(const QString& notice) {
    m_engineNotice->setText(notice);
    m_engineNotice->setVisible(!notice.trimmed().isEmpty());
}

void PropertyPanel::clearEngineFallbackNotice() {
    m_engineNotice->clear();
    m_engineNotice->setVisible(false);
}

void PropertyPanel::addPropRow(const QString& key, const QString& value, bool colorSwatch) {
    if (value.isEmpty()) return;
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    auto* kItem = new QTableWidgetItem(key);
    kItem->setForeground(ThemeManager::instance().colors().textSecondary);
    auto* vItem = new QTableWidgetItem(value);
    vItem->setToolTip(value);
    if (colorSwatch) {
        vItem->setIcon(makeColorSwatchIcon(value));
    }
    m_table->setItem(row, 0, kItem);
    m_table->setItem(row, 1, vItem);
}

void PropertyPanel::populateProperties(const UiNode& n) {
    m_table->setRowCount(0);
    const double scale = m_device.densityScale();
    const QString unit = m_device.capabilities().densityUnit;

    addPropRow(QStringLiteral("类名"), n.className);
    addPropRow(QStringLiteral("ID"), n.resourceId);
    addPropRow(QStringLiteral("文本"), n.text);
    addPropRow(QStringLiteral("描述"), n.contentDesc);
    if (!n.bounds.isEmpty()) {
        const QString pxStr = QStringLiteral("[%1,%2][%3,%4] (%5×%6px)")
                                  .arg(n.bounds.left()).arg(n.bounds.top())
                                  .arg(n.bounds.right() + 1).arg(n.bounds.bottom() + 1)
                                  .arg(n.bounds.width()).arg(n.bounds.height());
        const QString dpStr = QStringLiteral("%1×%2 %3")
                                  .arg(static_cast<int>(std::lround(n.bounds.width() / scale)))
                                  .arg(static_cast<int>(std::lround(n.bounds.height() / scale)))
                                  .arg(unit);
        addPropRow(QStringLiteral("坐标 (px)"), pxStr);
        addPropRow(QStringLiteral("尺寸 (%1)").arg(unit), dpStr);
    }
    addPropRow(QStringLiteral("可见性"), QString(n.visibilityChar) + (n.isVisible() ? QStringLiteral(" (可见)") : QStringLiteral(" (隐藏)")));
    addPropRow(QStringLiteral("透明度"), QString::number(n.alpha, 'f', 2));
    addPropRow(QStringLiteral("字色"), n.textColor, true);
    addPropRow(QStringLiteral("背景色"), n.backgroundColor, true);
    if (n.textSizeSp > 0.0f) {
        addPropRow(QStringLiteral("字号"), QString::number(n.textSizeSp, 'f', 1) +
                                              (m_device.platform == DevicePlatform::iOS ? QStringLiteral(" pt") : QStringLiteral(" sp")));
    }
    addPropRow(QStringLiteral("图片/资源"), n.drawableTag);
    if (!n.padding.isZero()) addPropRow(QStringLiteral("Padding"), n.padding.toDisplayString());
    if (!n.margin.isZero())  addPropRow(QStringLiteral("Margin"), n.margin.toDisplayString());

    QStringList states;
    if (n.isClickable())  states << QStringLiteral("clickable");
    if (n.isEnabled())    states << QStringLiteral("enabled");
    if (n.isFocusable())  states << QStringLiteral("focusable");
    if (n.isSelected())   states << QStringLiteral("selected");
    if (n.isChecked())    states << QStringLiteral("checked");
    if (n.isScrollable()) states << QStringLiteral("scrollable");
    addPropRow(QStringLiteral("状态"), states.join(QStringLiteral(", ")));

    addPropRow(QStringLiteral("内存地址"), n.memAddr);
    addPropRow(QStringLiteral("所属 VC"), n.hostViewController);
    addPropRow(QStringLiteral("变量名"), n.ivarName);
    addPropRow(QStringLiteral("包名"), n.packageName);
    addPropRow(QStringLiteral("附加信息"), n.extraInfo);
}

} // namespace dl
