#pragma once

#include "core/CoordinateMapper.h"
#include "inspector/ViewTreeArena.h"
#include "scrcpy/FrameBuffer.h"

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QVector>
#include <QWidget>

#include <memory>

namespace dl {

enum class CanvasMode {
    Interact = 0,
    Inspect = 1,
    Measure = 2,
};

class ScreenCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit ScreenCanvasWidget(QWidget* parent = nullptr);

    void setMode(CanvasMode mode);
    CanvasMode mode() const { return m_mode; }

    void setDeviceInfo(const QSize& deviceSize, int densityDpi, const QString& densityUnit);
    void setVideoSize(const QSize& videoSize);
    void updateFrameFromBuffer(LatestFrameBuffer& buffer);
    void clearFrame(const QString& placeholderText = {});

    void setFrozen(bool frozen);
    bool isFrozen() const { return m_frozen; }

    void setShowRulers(bool show);
    bool showRulers() const { return m_showRulers; }

    void setShowAllBounds(bool show);
    bool showAllBounds() const { return m_showAllBounds; }

    void setViewTree(std::shared_ptr<ViewTreeArena> arena);
    void setSelectedNode(uint32_t nodeId);
    uint32_t selectedNode() const { return m_selectedNode; }

    void cycleOverlap(int delta);
    QImage cropNodeImage(uint32_t nodeId) const;
    const QImage& currentFrame() const { return m_frame; }
    const CoordinateMapper& mapper() const { return m_mapper; }

signals:
    void pointerPressed(const QPoint& videoPos, const QSize& videoSize);
    void pointerMoved(const QPoint& videoPos, const QSize& videoSize);
    void pointerReleased(const QPoint& videoPos, const QSize& videoSize);
    void pointerCancelled();
    void wheelScrolled(const QPoint& videoPos, const QSize& videoSize, double hScroll, double vScroll);
    void keyPressed(int androidKeyCode, int qtKey);
    void textCommitted(const QString& text);

    void cursorDevicePosChanged(const QPoint& devicePos, bool inside);
    void pixelSampled(const QPoint& devicePos, const QColor& color, const QImage& patch3x3);
    void nodeSelected(uint32_t nodeId, int overlapIndex, int overlapCount);
    void nodeContextMenuRequested(uint32_t nodeId, const QPoint& globalPos);
    void packageFileDropped(const QString& filePath);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void samplePixelAt(const QPoint& devicePos);
    void drawRulers(QPainter& p, const QRectF& disp);
    void drawAllBoundsWireframe(QPainter& p);
    void drawMeasureOverlay(QPainter& p, const UiNode& base, const UiNode& target);
    void drawInspectTooltip(QPainter& p, const QPointF& cursorPos, const UiNode& node);

    static int mapQtKeyToAndroidKeyCode(int qtKey);

    CanvasMode m_mode = CanvasMode::Interact;
    CoordinateMapper m_mapper;
    QString m_densityUnit = QStringLiteral("dp");

    QImage m_frame;
    QString m_placeholder = QStringLiteral("连接设备后自动开始投屏");
    bool m_frozen = false;
    bool m_showRulers = true;
    bool m_showAllBounds = false;
    bool m_mouseDownInInteract = false;

    std::shared_ptr<ViewTreeArena> m_arena;
    uint32_t m_selectedNode = kInvalidNode;
    uint32_t m_hoveredNode = kInvalidNode;
    QVector<uint32_t> m_overlapCandidates;
    int m_overlapIndex = 0;

    QPointF m_lastCursorWidgetPos;
    QPoint m_lastDevicePos{-1, -1};
    QColor m_lastSampledColor;
    bool m_cursorInside = false;
};

} // namespace dl
