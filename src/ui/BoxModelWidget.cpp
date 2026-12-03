#include "ui/BoxModelWidget.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace dl {

BoxModelDiagram::BoxModelDiagram(QWidget* parent) : QWidget(parent) {
    setFixedHeight(86);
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
    const QRectF outer = QRectF(rect()).adjusted(4, 2, -4, -2);
    const QRectF mid = outer.adjusted(24, 15, -24, -15);
    const QRectF inner = mid.adjusted(24, 14, -24, -14);

    // Orange dashed margin box
    QPen marginPen(QColor(QStringLiteral("#FF9F0A")), 1.1, Qt::DashLine);
    p.setPen(marginPen);
    p.setBrush(QColor(255, 159, 10, 18));
    p.drawRoundedRect(outer, 4, 4);

    // Green dashed padding box
    QPen paddingPen(QColor(QStringLiteral("#30D158")), 1.1, Qt::DashLine);
    p.setPen(paddingPen);
    p.setBrush(QColor(48, 209, 88, 20));
    p.drawRoundedRect(mid, 3, 3);

    // Blue solid content box
    QPen contentPen(c.accent, 1.3, Qt::SolidLine);
    p.setPen(contentPen);
    p.setBrush(c.accentSoft);
    p.drawRoundedRect(inner, 3, 3);

    QFont f = font();
    f.setPixelSize(10);
    p.setFont(f);

    auto fmtInset = [](int v) -> QString { return v == 0 ? QStringLiteral("0") : QString::number(v); };

    if (!m_hasNode) {
        p.setPen(c.textSecondary);
        p.drawText(inner, Qt::AlignCenter, QStringLiteral("未选中控件"));
        return;
    }

    // Margin values
    p.setPen(QColor(QStringLiteral("#FF9F0A")));
    p.drawText(QRectF(outer.left(), outer.top(), outer.width(), 14), Qt::AlignCenter, fmtInset(m_margin.top));
    p.drawText(QRectF(outer.left(), outer.bottom() - 14, outer.width(), 14), Qt::AlignCenter, fmtInset(m_margin.bottom));
    p.drawText(QRectF(outer.left(), outer.top(), 24, outer.height()), Qt::AlignCenter, fmtInset(m_margin.left));
    p.drawText(QRectF(outer.right() - 24, outer.top(), 24, outer.height()), Qt::AlignCenter, fmtInset(m_margin.right));

    // Padding values
    p.setPen(QColor(QStringLiteral("#30D158")));
    p.drawText(QRectF(mid.left(), mid.top(), mid.width(), 13), Qt::AlignCenter, fmtInset(m_padding.top));
    p.drawText(QRectF(mid.left(), mid.bottom() - 13, mid.width(), 13), Qt::AlignCenter, fmtInset(m_padding.bottom));
    p.drawText(QRectF(mid.left(), mid.top(), 24, mid.height()), Qt::AlignCenter, fmtInset(m_padding.left));
    p.drawText(QRectF(mid.right() - 24, mid.top(), 24, mid.height()), Qt::AlignCenter, fmtInset(m_padding.right));

    // Center size in dp/vp/pt
    const int wUnit = static_cast<int>(std::lround(m_bounds.width() / m_scale));
    const int hUnit = static_cast<int>(std::lround(m_bounds.height() / m_scale));
    p.setPen(c.textPrimary);
    QFont bf = f;
    bf.setWeight(QFont::DemiBold);
    p.setFont(bf);
    p.drawText(inner, Qt::AlignCenter, QStringLiteral("%1×%2 %3").arg(wUnit).arg(hUnit).arg(m_unit));
}

MagnifierSwatch::MagnifierSwatch(QWidget* parent) : QWidget(parent) {
    setFixedSize(30, 30);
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
    const auto& c = ThemeManager::instance().colors();
    if (m_patch.isNull() || m_patch.width() < 3 || m_patch.height() < 3) {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.surfaceBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);
        return;
    }

    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            p.fillRect(x * 10, y * 10, 10, 10, m_patch.pixelColor(x, y));
        }
    }
    p.setPen(QPen(c.hairline, 1));
    p.drawRect(0, 0, 29, 29);
    // Highlight center pixel cell
    p.setPen(QPen(Qt::white, 1.2));
    p.drawRect(10, 10, 10, 10);
}

BoxModelWidget::BoxModelWidget(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 2, 0, 4);
    root->setSpacing(6);

    // Top eyedropper strip
    auto* eyeRow = new QHBoxLayout();
    eyeRow->setSpacing(8);
    m_magnifier = new MagnifierSwatch(this);
    eyeRow->addWidget(m_magnifier);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(1);
    m_colorHexLabel = new QLabel(QStringLiteral("#——"), this);
    QFont hf = m_colorHexLabel->font();
    hf.setPixelSize(12);
    hf.setWeight(QFont::DemiBold);
    m_colorHexLabel->setFont(hf);
    m_colorHexLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    m_coordLabel = new QLabel(QStringLiteral("移动画布吸取像素"), this);
    m_coordLabel->setProperty("muted", true);
    QFont cf = m_coordLabel->font();
    cf.setPixelSize(10);
    m_coordLabel->setFont(cf);
    m_coordLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    infoCol->addWidget(m_colorHexLabel);
    infoCol->addWidget(m_coordLabel);
    eyeRow->addLayout(infoCol, 1);

    m_copyColorBtn = new QPushButton(this);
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
    root->addLayout(eyeRow);

    m_diagram = new BoxModelDiagram(this);
    root->addWidget(m_diagram);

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
