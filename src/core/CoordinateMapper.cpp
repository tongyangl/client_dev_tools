#include "core/CoordinateMapper.h"

#include <algorithm>
#include <cmath>

namespace dl {

QSize CoordinateMapper::effectiveDeviceSize() const {
    if (m_deviceSize.isEmpty()) {
        return m_videoSize;
    }
    if (!m_videoSize.isEmpty()) {
        const bool videoLandscape = m_videoSize.width() > m_videoSize.height();
        const bool deviceLandscape = m_deviceSize.width() > m_deviceSize.height();
        if (videoLandscape != deviceLandscape) {
            return QSize(m_deviceSize.height(), m_deviceSize.width());
        }
    }
    return m_deviceSize;
}

QRectF CoordinateMapper::displayRect() const {
    const QSize refSize = !m_videoSize.isEmpty() ? m_videoSize : effectiveDeviceSize();
    if (refSize.isEmpty() || m_widgetSize.isEmpty()) {
        return {};
    }

    const double availW = std::max(1.0, static_cast<double>(m_widgetSize.width()) - 2.0 * kPadding);
    const double availH = std::max(1.0, static_cast<double>(m_widgetSize.height()) - 2.0 * kPadding);

    const double scale = std::min(availW / static_cast<double>(refSize.width()),
                                  availH / static_cast<double>(refSize.height()));
    const double drawW = static_cast<double>(refSize.width()) * scale;
    const double drawH = static_cast<double>(refSize.height()) * scale;

    const double x = (static_cast<double>(m_widgetSize.width()) - drawW) * 0.5;
    const double y = (static_cast<double>(m_widgetSize.height()) - drawH) * 0.5;
    return QRectF(x, y, drawW, drawH);
}

QPoint CoordinateMapper::widgetToDevice(const QPointF& pos) const {
    const QRectF disp = displayRect();
    const QSize dev = effectiveDeviceSize();
    if (disp.isEmpty() || dev.isEmpty() || !disp.contains(pos)) {
        return QPoint(-1, -1);
    }

    const double nx = (pos.x() - disp.left()) / disp.width();
    const double ny = (pos.y() - disp.top()) / disp.height();

    const int dx = static_cast<int>(std::lround(nx * static_cast<double>(dev.width())));
    const int dy = static_cast<int>(std::lround(ny * static_cast<double>(dev.height())));
    return QPoint(std::clamp(dx, 0, dev.width() - 1),
                  std::clamp(dy, 0, dev.height() - 1));
}

QPoint CoordinateMapper::widgetToVideo(const QPointF& pos) const {
    const QRectF disp = displayRect();
    const QSize vid = !m_videoSize.isEmpty() ? m_videoSize : effectiveDeviceSize();
    if (disp.isEmpty() || vid.isEmpty()) {
        return QPoint(-1, -1);
    }

    const double nx = std::clamp((pos.x() - disp.left()) / disp.width(), 0.0, 1.0);
    const double ny = std::clamp((pos.y() - disp.top()) / disp.height(), 0.0, 1.0);

    const int vx = static_cast<int>(std::lround(nx * static_cast<double>(vid.width())));
    const int vy = static_cast<int>(std::lround(ny * static_cast<double>(vid.height())));
    return QPoint(std::clamp(vx, 0, vid.width() - 1),
                  std::clamp(vy, 0, vid.height() - 1));
}

QPointF CoordinateMapper::deviceToWidget(const QPoint& pt) const {
    const QRectF disp = displayRect();
    const QSize dev = effectiveDeviceSize();
    if (disp.isEmpty() || dev.isEmpty()) {
        return {};
    }

    const double nx = static_cast<double>(pt.x()) / static_cast<double>(dev.width());
    const double ny = static_cast<double>(pt.y()) / static_cast<double>(dev.height());
    return QPointF(disp.left() + nx * disp.width(),
                   disp.top() + ny * disp.height());
}

QRectF CoordinateMapper::deviceToWidget(const QRect& rect) const {
    if (rect.isEmpty()) {
        return {};
    }
    const QPointF tl = deviceToWidget(rect.topLeft());
    const QPointF br = deviceToWidget(QPoint(rect.right() + 1, rect.bottom() + 1));
    return QRectF(tl, br).normalized();
}

double CoordinateMapper::pxToDp(double px) const {
    const double scale = m_densityDpi > 0 ? static_cast<double>(m_densityDpi) / 160.0 : 2.625;
    return px / scale;
}

int CoordinateMapper::pxToDpRounded(int px) const {
    return static_cast<int>(std::lround(pxToDp(static_cast<double>(px))));
}

} // namespace dl
