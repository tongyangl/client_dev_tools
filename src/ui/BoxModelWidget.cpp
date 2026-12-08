#include "ui/BoxModelWidget.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace dl {

BoxModelDiagram::BoxModelDiagram(QWidget* parent) : QWidget(parent) {
    setFixedHeight(96);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void BoxModelDiagram::setNodeMetrics(const QRect& bounds, const Insets& margin, const Insets& padding,
                                     double densityScale, const QString& densityUnit) {
    m_hasNode = !bounds.isEmpty();
    m_bounds = bounds;
    m_margin = margin;
    m_padding = padding;
    m_scale = densityScale > 0.1 ? densityScale : 2.625;
    m_unit = densityUnit.isEmpty() ? QStringLiteral("dp") : densityUnit;
    update();
}

void BoxModelDiagram::clear() {
    m_hasNode = false;
    update();
}

void BoxModelDiagram::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& c = ThemeManager::instance().colors();
    const QRectF outer = QRectF(rect()).adjusted(2, 2, -2, -2);
    const QRectF mid = outer.adjusted(26, 17, -26, -17);
    const QRectF inner = mid.adjusted(26, 16, -26, -16);

    QPen marginPen(QColor(QStringLiteral("#FF9F0A")), 1.1, Qt::DashLine);
    p.setPen(marginPen);
    p.setBrush(QColor(255, 159, 10, 20));
    p.drawRoundedRect(outer, 6, 6);

    QPen paddingPen(QColor(QStringLiteral("#30D158")), 1.1, Qt::DashLine);
    p.setPen(paddingPen);
    p.setBrush(QColor(48, 209, 88, 22));
    p.drawRoundedRect(mid, 5, 5);

    QPen contentPen(c.accent, 1.3, Qt::SolidLine);
    p.setPen(contentPen);
    p.setBrush(c.accentSoft);
    p.drawRoundedRect(inner, 4, 4);

    QFont f = font();
    f.setPixelSize(9);
    p.setFont(f);

    p.setPen(QColor(QStringLiteral("#D97706")));
    p.drawText(QRectF(outer.left() + 6, outer.top() + 2, 42, 13), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Margin"));
    p.setPen(QColor(QStringLiteral("#1E9E45")));
    p.drawText(QRectF(mid.left() + 6, mid.top() + 2, 46, 13), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Padding"));

    auto fmtInset = [](int v) -> QString { return v == 0 ? QStringLiteral("0") : QString::number(v); };

    if (!m_hasNode) {
        p.setPen(c.textSecondary);
        QFont ef = font();
        ef.setPixelSize(10);
        p.setFont(ef);
        p.drawText(inner, Qt::AlignCenter, QStringLiteral("未选中控件"));
        return;
    }

    p.setPen(QColor(QStringLiteral("#FF9F0A")));
    p.drawText(QRectF(outer.left(), outer.top() + 1, outer.width(), 14), Qt::AlignCenter, fmtInset(m_margin.top));
    p.drawText(QRectF(outer.left(), outer.bottom() - 15, outer.width(), 14), Qt::AlignCenter, fmtInset(m_margin.bottom));
    p.drawText(QRectF(outer.left(), outer.top(), 26, outer.height()), Qt::AlignCenter, fmtInset(m_margin.left));
    p.drawText(QRectF(outer.right() - 26, outer.top(), 26, outer.height()), Qt::AlignCenter, fmtInset(m_margin.right));

    p.setPen(QColor(QStringLiteral("#30D158")));
    p.drawText(QRectF(mid.left(), mid.top() + 1, mid.width(), 13), Qt::AlignCenter, fmtInset(m_padding.top));
    p.drawText(QRectF(mid.left(), mid.bottom() - 14, mid.width(), 13), Qt::AlignCenter, fmtInset(m_padding.bottom));
    p.drawText(QRectF(mid.left(), mid.top(), 26, mid.height()), Qt::AlignCenter, fmtInset(m_padding.left));
    p.drawText(QRectF(mid.right() - 26, mid.top(), 26, mid.height()), Qt::AlignCenter, fmtInset(m_padding.right));

    const int wUnit = static_cast<int>(std::lround(m_bounds.width() / m_scale));
    const int hUnit = static_cast<int>(std::lround(m_bounds.height() / m_scale));
    p.setPen(c.textPrimary);
    QFont bf = font();
    bf.setPixelSize(11);
    bf.setWeight(QFont::DemiBold);
    p.setFont(bf);
    p.drawText(inner, Qt::AlignCenter, QStringLiteral("%1×%2 %3").arg(wUnit).arg(hUnit).arg(m_unit));
}

MagnifierSwatch::MagnifierSwatch(QWidget* parent) : QWidget(parent) {
    setFixedSize(36, 36);
}

void MagnifierSwatch::setSample(const QImage& patch3x3, const QColor& centerColor) {
    m_patch = patch3x3;
    m_centerColor = centerColor;
    update();
}

void MagnifierSwatch::clear() {
    m_patch = QImage();
    m_centerColor = QColor();
    update();
}

void MagnifierSwatch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto& c = ThemeManager::instance().colors();
    if (m_patch.isNull() || m_patch.width() < 3 || m_patch.height() < 3) {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.windowBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);
        return;
    }

    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            p.fillRect(x * 12, y * 12, 12, 12, m_patch.pixelColor(x, y));
        }
    }
    p.setPen(QPen(c.hairline, 1));
    p.drawRoundedRect(0, 0, 35, 35, 5, 5);
    p.setPen(QPen(Qt::white, 1.4));
    p.drawRect(12, 12, 12, 12);
}

BoxModelWidget::BoxModelWidget(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    // Card 1: Eyedropper color card
    auto* eyeCard = new QFrame(this);
    eyeCard->setProperty("card", true);
    auto* eyeRow = new QHBoxLayout(eyeCard);
    eyeRow->setContentsMargins(10, 8, 10, 8);
    eyeRow->setSpacing(10);

    m_magnifier = new MagnifierSwatch(eyeCard);
    eyeRow->addWidget(m_magnifier);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(2);
    m_colorHexLabel = new QLabel(QStringLiteral("#——"), eyeCard);
    QFont hf = m_colorHexLabel->font();
    hf.setPixelSize(12);
    hf.setWeight(QFont::DemiBold);
    m_colorHexLabel->setFont(hf);
    m_colorHexLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    m_coordLabel = new QLabel(QStringLiteral("移动画布吸取像素"), eyeCard);
    m_coordLabel->setProperty("muted", true);
    QFont cf = m_coordLabel->font();
    cf.setPixelSize(10);
    m_coordLabel->setFont(cf);
    m_coordLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    infoCol->addWidget(m_colorHexLabel);
    infoCol->addWidget(m_coordLabel);
    eyeRow->addLayout(infoCol, 1);

    m_copyColorBtn = new QPushButton(eyeCard);
    m_copyColorBtn->setProperty("role", QStringLiteral("iconToggle"));
    m_copyColorBtn->setFixedSize(26, 26);
    m_copyColorBtn->setToolTip(QStringLiteral("复制吸管色值"));
    m_copyColorBtn->setEnabled(false);
    connect(m_copyColorBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentHex.isEmpty()) {
            QApplication::clipboard()->setText(m_currentHex);
        }
    });
    eyeRow->addWidget(m_copyColorBtn);
    root->addWidget(eyeCard);

    // Card 2: Box Model card
    auto* boxCard = new QFrame(this);
    boxCard->setProperty("card", true);
    auto* bcl = new QVBoxLayout(boxCard);
    bcl->setContentsMargins(10, 8, 10, 8);
    bcl->setSpacing(6);

    auto* boxTitle = new QLabel(QStringLiteral("盒模型 (Box Model)"), boxCard);
    QFont btf = boxTitle->font();
    btf.setPixelSize(11);
    btf.setWeight(QFont::DemiBold);
    boxTitle->setFont(btf);
    boxTitle->setProperty("muted", true);
    bcl->addWidget(boxTitle);

    m_diagram = new BoxModelDiagram(boxCard);
    bcl->addWidget(m_diagram);
    root->addWidget(boxCard);

    auto refreshIcons = [this]() {
        m_copyColorBtn->setIcon(IconFactory::make(IconId::Copy, ThemeManager::instance().colors().textSecondary, 14));
    };
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, refreshIcons);
    refreshIcons();
}

void BoxModelWidget::setNode(const UiNode* node, double densityScale, const QString& densityUnit) {
    if (!node) {
        m_diagram->clear();
        return;
    }
    m_diagram->setNodeMetrics(node->bounds, node->margin, node->padding, densityScale, densityUnit);
}

void BoxModelWidget::setPixelSample(const QPoint& devicePos, const QColor& color, const QImage& patch3x3) {
    m_magnifier->setSample(patch3x3, color);
    m_currentHex = color.name(QColor::HexRgb).toUpper();
    m_colorHexLabel->setText(m_currentHex);
    m_coordLabel->setText(QStringLiteral("(%1, %2) RGB(%3,%4,%5)")
                              .arg(devicePos.x()).arg(devicePos.y())
                              .arg(color.red()).arg(color.green()).arg(color.blue()));
    m_copyColorBtn->setEnabled(true);
}

void BoxModelWidget::clear() {
    m_diagram->clear();
    m_magnifier->clear();
    m_currentHex.clear();
    m_colorHexLabel->setText(QStringLiteral("#——"));
    m_coordLabel->setText(QStringLiteral("移动画布吸取像素"));
    m_copyColorBtn->setEnabled(false);
}

} // namespace dl
