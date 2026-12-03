#include "ui/IconFactory.h"

#include "ui/ThemeManager.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cmath>

namespace dl {

namespace {

QPixmap renderVectorIcon(IconId id, const QColor& color, int size) {
    constexpr qreal dpr = 2.0;
    QPixmap pm(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(size) / 24.0;
    p.scale(s, s);

    QPen pen(color, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (id) {
    case IconId::SidebarLeft:
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 2.5, 2.5);
        p.drawLine(QPointF(9, 4), QPointF(9, 20));
        break;
    case IconId::TreePanel:
        p.drawRect(QRectF(4, 4, 5, 4));
        p.drawRect(QRectF(12, 10, 8, 4));
        p.drawRect(QRectF(12, 16, 8, 4));
        p.drawLine(QPointF(6.5, 8), QPointF(6.5, 18));
        p.drawLine(QPointF(6.5, 12), QPointF(12, 12));
        p.drawLine(QPointF(6.5, 18), QPointF(12, 18));
        break;
    case IconId::InspectorPanel:
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 2.5, 2.5);
        p.drawLine(QPointF(15, 4), QPointF(15, 20));
        p.drawLine(QPointF(17.5, 9), QPointF(19, 9));
        p.drawLine(QPointF(17.5, 13), QPointF(19, 13));
        break;
    case IconId::ChevronLeft:
        p.drawPolyline(QPolygonF({QPointF(15, 5), QPointF(8, 12), QPointF(15, 19)}));
        break;
    case IconId::ChevronRight:
        p.drawPolyline(QPolygonF({QPointF(9, 5), QPointF(16, 12), QPointF(9, 19)}));
        break;
    case IconId::Refresh:
        p.drawArc(QRectF(4.5, 4.5, 15, 15), 35 * 16, 290 * 16);
        p.drawPolyline(QPolygonF({QPointF(15.5, 4.5), QPointF(19.5, 5.5), QPointF(18.5, 9.5)}));
        break;
    case IconId::Cursor: {
        QPainterPath path;
        path.moveTo(6, 4);
        path.lineTo(18, 13);
        path.lineTo(12.5, 14);
        path.lineTo(10, 20);
        path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case IconId::Crosshair:
        p.drawEllipse(QPointF(12, 12), 6.5, 6.5);
        p.drawLine(QPointF(12, 2.5), QPointF(12, 6));
        p.drawLine(QPointF(12, 18), QPointF(12, 21.5));
        p.drawLine(QPointF(2.5, 12), QPointF(6, 12));
        p.drawLine(QPointF(18, 12), QPointF(21.5, 12));
        break;
    case IconId::Ruler:
        p.save();
        p.translate(12, 12);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-10, -3.5, 20, 7), 1.5, 1.5);
        for (int x = -6; x <= 6; x += 3) {
            p.drawLine(QPointF(x, -3.5), QPointF(x, -0.5));
        }
        p.restore();
        break;
    case IconId::Snowflake:
        for (int i = 0; i < 3; ++i) {
            p.save();
            p.translate(12, 12);
            p.rotate(i * 60);
            p.drawLine(QPointF(0, -8.5), QPointF(0, 8.5));
            p.drawPolyline(QPolygonF({QPointF(-2.5, -6), QPointF(0, -4), QPointF(2.5, -6)}));
            p.drawPolyline(QPolygonF({QPointF(-2.5, 6), QPointF(0, 4), QPointF(2.5, 6)}));
            p.restore();
        }
        break;
    case IconId::GridBounds:
        p.drawRect(QRectF(4, 4, 16, 16));
        p.drawLine(QPointF(4, 10), QPointF(20, 10));
        p.drawLine(QPointF(10, 10), QPointF(10, 20));
        break;
    case IconId::Terminal:
        p.drawRoundedRect(QRectF(3, 4.5, 18, 15), 2.5, 2.5);
        p.drawPolyline(QPolygonF({QPointF(7, 9.5), QPointF(10.5, 12.5), QPointF(7, 15.5)}));
        p.drawLine(QPointF(12.5, 15.5), QPointF(17, 15.5));
        break;
    case IconId::Layers:
        p.drawPolygon(QPolygonF({QPointF(12, 4), QPointF(20, 8.5), QPointF(12, 13), QPointF(4, 8.5)}));
        p.drawPolyline(QPolygonF({QPointF(4, 13), QPointF(12, 17.5), QPointF(20, 13)}));
        p.drawPolyline(QPolygonF({QPointF(4, 17), QPointF(12, 21), QPointF(20, 17)}));
        break;
    case IconId::Sliders:
        p.drawLine(QPointF(4, 7), QPointF(20, 7));
        p.drawLine(QPointF(4, 12), QPointF(20, 12));
        p.drawLine(QPointF(4, 17), QPointF(20, 17));
        p.setBrush(color);
        p.drawEllipse(QPointF(9, 7), 2, 2);
        p.drawEllipse(QPointF(15, 12), 2, 2);
        p.drawEllipse(QPointF(11, 17), 2, 2);
        break;
    case IconId::Package:
        p.drawPolygon(QPolygonF({QPointF(12, 3.5), QPointF(20, 7.5), QPointF(20, 16.5),
                                 QPointF(12, 20.5), QPointF(4, 16.5), QPointF(4, 7.5)}));
        p.drawPolyline(QPolygonF({QPointF(4, 7.5), QPointF(12, 11.5), QPointF(20, 7.5)}));
        p.drawLine(QPointF(12, 11.5), QPointF(12, 20.5));
        break;
    case IconId::Link:
        p.drawRoundedRect(QRectF(4, 9, 8.5, 6), 3, 3);
        p.drawRoundedRect(QRectF(11.5, 9, 8.5, 6), 3, 3);
        break;
    case IconId::Back:
        p.drawLine(QPointF(19, 12), QPointF(6, 12));
        p.drawPolyline(QPolygonF({QPointF(11, 6.5), QPointF(5.5, 12), QPointF(11, 17.5)}));
        break;
    case IconId::Home:
        p.drawPolyline(QPolygonF({QPointF(4, 11), QPointF(12, 4), QPointF(20, 11)}));
        p.drawPolyline(QPolygonF({QPointF(6.5, 9.5), QPointF(6.5, 19.5), QPointF(17.5, 19.5), QPointF(17.5, 9.5)}));
        break;
    case IconId::Recents:
        p.drawRoundedRect(QRectF(5, 5, 14, 14), 2.5, 2.5);
        break;
    case IconId::Camera:
        p.drawRoundedRect(QRectF(3.5, 6.5, 17, 13), 2.5, 2.5);
        p.drawPolyline(QPolygonF({QPointF(8, 6.5), QPointF(9.5, 4), QPointF(14.5, 4), QPointF(16, 6.5)}));
        p.drawEllipse(QPointF(12, 13), 3.5, 3.5);
        break;
    case IconId::Stop:
        p.drawEllipse(QPointF(12, 12), 8.5, 8.5);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(8.5, 8.5, 7, 7), 1.2, 1.2);
        break;
    case IconId::Trash:
        p.drawLine(QPointF(4, 6.5), QPointF(20, 6.5));
        p.drawPolyline(QPolygonF({QPointF(9, 6.5), QPointF(9.5, 4), QPointF(14.5, 4), QPointF(15, 6.5)}));
        p.drawPolyline(QPolygonF({QPointF(6, 6.5), QPointF(7, 20), QPointF(17, 20), QPointF(18, 6.5)}));
        p.drawLine(QPointF(10, 10.5), QPointF(10, 16.5));
        p.drawLine(QPointF(14, 10.5), QPointF(14, 16.5));
        break;
    case IconId::Clipboard:
        p.drawRoundedRect(QRectF(5.5, 5, 13, 15.5), 2, 2);
        p.drawRoundedRect(QRectF(9, 3, 6, 3.5), 1, 1);
        break;
    case IconId::Sync:
        p.drawArc(QRectF(5, 5, 14, 14), 20 * 16, 140 * 16);
        p.drawArc(QRectF(5, 5, 14, 14), 200 * 16, 140 * 16);
        p.drawPolyline(QPolygonF({QPointF(16, 4.5), QPointF(19, 6.5), QPointF(16.5, 9)}));
        p.drawPolyline(QPolygonF({QPointF(8, 19.5), QPointF(5, 17.5), QPointF(7.5, 15)}));
        break;
    case IconId::Send:
        p.drawPolygon(QPolygonF({QPointF(4, 5), QPointF(20.5, 12), QPointF(4, 19), QPointF(7.5, 12)}));
        p.drawLine(QPointF(7.5, 12), QPointF(14, 12));
        break;
    case IconId::Copy:
        p.drawRoundedRect(QRectF(8.5, 8.5, 11, 11.5), 2, 2);
        p.drawPolyline(QPolygonF({QPointF(6, 15.5), QPointF(4.5, 15.5), QPointF(4.5, 4.5),
                                  QPointF(15.5, 4.5), QPointF(15.5, 6)}));
        break;
    case IconId::Eyedropper:
        p.drawLine(QPointF(14, 6), QPointF(18, 10));
        p.drawLine(QPointF(15, 9), QPointF(7, 17));
        p.drawLine(QPointF(12, 6), QPointF(19, 13));
        p.drawLine(QPointF(5, 19), QPointF(7, 17));
        p.drawEllipse(QPointF(17.5, 6.5), 2.2, 2.2);
        break;
    case IconId::Sun:
        p.drawEllipse(QPointF(12, 12), 4.2, 4.2);
        for (int i = 0; i < 8; ++i) {
            const qreal rad = i * M_PI / 4.0;
            p.drawLine(QPointF(12 + std::cos(rad) * 6.8, 12 + std::sin(rad) * 6.8),
                       QPointF(12 + std::cos(rad) * 9.2, 12 + std::sin(rad) * 9.2));
        }
        break;
    case IconId::Moon: {
        QPainterPath path;
        path.addEllipse(QPointF(12, 12), 7.5, 7.5);
        QPainterPath cut;
        cut.addEllipse(QPointF(15.5, 9.5), 6.2, 6.2);
        p.drawPath(path.subtracted(cut));
        break;
    }
    case IconId::Settings:
        p.drawEllipse(QPointF(12, 12), 3.2, 3.2);
        p.drawEllipse(QPointF(12, 12), 7.2, 7.2);
        for (int i = 0; i < 8; ++i) {
            const qreal rad = i * M_PI / 4.0;
            p.drawLine(QPointF(12 + std::cos(rad) * 7.2, 12 + std::sin(rad) * 7.2),
                       QPointF(12 + std::cos(rad) * 9.5, 12 + std::sin(rad) * 9.5));
        }
        break;
    case IconId::Warning:
        p.drawPolygon(QPolygonF({QPointF(12, 3.5), QPointF(21, 19.5), QPointF(3, 19.5)}));
        p.drawLine(QPointF(12, 9.5), QPointF(12, 14));
        p.setBrush(color);
        p.drawEllipse(QPointF(12, 16.8), 0.9, 0.9);
        break;
    }

    return pm;
}

} // namespace

QIcon IconFactory::make(IconId id, const QColor& color, int size) {
    return QIcon(renderVectorIcon(id, color, size));
}

QIcon IconFactory::makeThemed(IconId id, int size) {
    return make(id, ThemeManager::instance().colors().textPrimary, size);
}

QIcon IconFactory::makeToggle(IconId id, const QColor& normalColor, const QColor& activeColor, int size) {
    QIcon icon;
    icon.addPixmap(renderVectorIcon(id, normalColor, size), QIcon::Normal, QIcon::Off);
    icon.addPixmap(renderVectorIcon(id, activeColor, size), QIcon::Normal, QIcon::On);
    return icon;
}

QIcon IconFactory::makeDot(const QColor& color, int diameter) {
    constexpr qreal dpr = 2.0;
    QPixmap pm(static_cast<int>(diameter * dpr), static_cast<int>(diameter * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QRectF(0.5, 0.5, diameter - 1.0, diameter - 1.0));
    return QIcon(pm);
}

} // namespace dl
