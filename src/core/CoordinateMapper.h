#pragma once

#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>

namespace dl {

class CoordinateMapper {
public:
    static constexpr double kPadding = 12.0;

    void setWidgetSize(const QSize& size) { m_widgetSize = size; }
    void setVideoSize(const QSize& size) { m_videoSize = size; }
    void setDeviceSize(const QSize& size) { m_deviceSize = size; }
    void setDensityDpi(int dpi) { m_densityDpi = dpi > 0 ? dpi : 420; }

    QSize widgetSize() const { return m_widgetSize; }
    QSize videoSize() const { return m_videoSize; }
    QSize deviceSize() const { return m_deviceSize; }
    int densityDpi() const { return m_densityDpi; }

    QSize effectiveDeviceSize() const;
    QRectF displayRect() const;

    QPoint widgetToDevice(const QPointF& pos) const;
    QPoint widgetToVideo(const QPointF& pos) const;
    QPointF deviceToWidget(const QPoint& pt) const;
    QRectF deviceToWidget(const QRect& rect) const;

    double pxToDp(double px) const;
    int pxToDpRounded(int px) const;

private:
    QSize m_widgetSize;
    QSize m_videoSize;
    QSize m_deviceSize;
    int m_densityDpi = 420;
};

} // namespace dl
