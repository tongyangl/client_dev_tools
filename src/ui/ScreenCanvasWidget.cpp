#include "ui/ScreenCanvasWidget.h"

#include "ui/ThemeManager.h"

#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace dl {

ScreenCanvasWidget::ScreenCanvasWidget(QWidget* parent) : QWidget(parent) {
    // Pure QWidget opaque paint (NO QOpenGLWidget per Engineering Redline #1)
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240, 320);
}

void ScreenCanvasWidget::setMode(CanvasMode mode) {
    if (m_mode == mode) return;
    if (m_mouseDownInInteract) {
        m_mouseDownInInteract = false;
        emit pointerCancelled();
    }
    m_mode = mode;
    setCursor(mode == CanvasMode::Interact ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}

void ScreenCanvasWidget::setDeviceInfo(const QSize& deviceSize, int densityDpi, const QString& densityUnit) {
    m_mapper.setDeviceSize(deviceSize);
    m_mapper.setDensityDpi(densityDpi);
    m_densityUnit = densityUnit.isEmpty() ? QStringLiteral("dp") : densityUnit;
    update();
}

void ScreenCanvasWidget::setVideoSize(const QSize& videoSize) {
    m_mapper.setVideoSize(videoSize);
    update();
}

void ScreenCanvasWidget::updateFrameFromBuffer(LatestFrameBuffer& buffer) {
    if (m_frozen) {
        // Consume silently to avoid stale buffer accumulation while frozen
        QImage discard;
        buffer.consumeLatest(discard);
        return;
    }
    if (buffer.consumeLatest(m_frame)) {
        if (!m_frame.isNull()) {
            m_mapper.setVideoSize(m_frame.size());
        }
        // Partial repaint only of display area for low CPU/memory footprint
        const QRect dirty = m_mapper.displayRect().toAlignedRect().adjusted(-2, -2, 2, 2);
        update(dirty.isValid() ? dirty : rect());
    }
}

void ScreenCanvasWidget::clearFrame(const QString& placeholderText) {
    m_frame = QImage();
    if (!placeholderText.isEmpty()) {
        m_placeholder = placeholderText;
    }
    update();
}

void ScreenCanvasWidget::setFrozen(bool frozen) {
    m_frozen = frozen;
    update();
}

void ScreenCanvasWidget::setShowRulers(bool show) {
    m_showRulers = show;
    update();
}

void ScreenCanvasWidget::setShowAllBounds(bool show) {
    m_showAllBounds = show;
    update();
}

void ScreenCanvasWidget::setViewTree(std::shared_ptr<ViewTreeArena> arena) {
    m_arena = std::move(arena);
    m_selectedNode = kInvalidNode;
    m_hoveredNode = kInvalidNode;
    m_overlapCandidates.clear();
    m_overlapIndex = 0;
    if (m_arena && !m_arena->screenSize().isEmpty() && m_mapper.deviceSize().isEmpty()) {
        m_mapper.setDeviceSize(m_arena->screenSize());
    }
    update();
}

void ScreenCanvasWidget::setSelectedNode(uint32_t nodeId) {
    if (m_selectedNode == nodeId) return;
    m_selectedNode = nodeId;
    update();
}

void ScreenCanvasWidget::cycleOverlap(int delta) {
    if (m_overlapCandidates.size() <= 1) return;
    const int n = static_cast<int>(m_overlapCandidates.size());
    m_overlapIndex = (m_overlapIndex + delta % n + n) % n;
    m_selectedNode = m_overlapCandidates[m_overlapIndex];
    emit nodeSelected(m_selectedNode, m_overlapIndex, n);
    update();
}

QImage ScreenCanvasWidget::cropNodeImage(uint32_t nodeId) const {
    if (m_frame.isNull() || !m_arena) return {};
    const UiNode* node = m_arena->node(nodeId);
    if (!node || node->bounds.isEmpty()) return {};

    const QSize dev = m_mapper.effectiveDeviceSize();
    if (dev.isEmpty()) return {};

    const double sx = static_cast<double>(m_frame.width()) / dev.width();
    const double sy = static_cast<double>(m_frame.height()) / dev.height();
    QRect crop(static_cast<int>(std::floor(node->bounds.left() * sx)),
               static_cast<int>(std::floor(node->bounds.top() * sy)),
               std::max(1, static_cast<int>(std::ceil(node->bounds.width() * sx))),
               std::max(1, static_cast<int>(std::ceil(node->bounds.height() * sy))));
    crop = crop.intersected(m_frame.rect());
    return crop.isEmpty() ? QImage() : m_frame.copy(crop);
}

void ScreenCanvasWidget::resizeEvent(QResizeEvent* event) {
    m_mapper.setWidgetSize(size());
    QWidget::resizeEvent(event);
}

void ScreenCanvasWidget::samplePixelAt(const QPoint& devicePos) {
    if (m_frame.isNull()) return;
    const QSize dev = m_mapper.effectiveDeviceSize();
    if (dev.isEmpty()) return;

    const int fx = std::clamp(static_cast<int>(std::lround(
                                  static_cast<double>(devicePos.x()) * (m_frame.width() - 1) / std::max(1, dev.width() - 1))),
                              0, m_frame.width() - 1);
    const int fy = std::clamp(static_cast<int>(std::lround(
                                  static_cast<double>(devicePos.y()) * (m_frame.height() - 1) / std::max(1, dev.height() - 1))),
                              0, m_frame.height() - 1);

    m_lastSampledColor = m_frame.pixelColor(fx, fy);
    QImage patch(3, 3, QImage::Format_RGB32);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int px = std::clamp(fx + dx, 0, m_frame.width() - 1);
            const int py = std::clamp(fy + dy, 0, m_frame.height() - 1);
            patch.setPixelColor(dx + 1, dy + 1, m_frame.pixelColor(px, py));
        }
    }
    emit pixelSampled(devicePos, m_lastSampledColor, patch);
}

void ScreenCanvasWidget::mousePressEvent(QMouseEvent* event) {
    setFocus(Qt::MouseFocusReason);
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    if (m_mode == CanvasMode::Interact) {
        const QSize vid = !m_mapper.videoSize().isEmpty() ? m_mapper.videoSize() : m_mapper.effectiveDeviceSize();
        const QPoint vp = m_mapper.widgetToVideo(event->position());
        if (vp.x() >= 0 && !vid.isEmpty()) {
            m_mouseDownInInteract = true;
            emit pointerPressed(vp, vid);
        }
        return;
    }

    const QPoint dp = m_mapper.widgetToDevice(event->position());
    if (dp.x() >= 0 && m_arena) {
        m_overlapCandidates = m_arena->hitTestAll(dp);
        if (!m_overlapCandidates.isEmpty()) {
            m_overlapIndex = 0;
            m_selectedNode = m_overlapCandidates.first();
            emit nodeSelected(m_selectedNode, 0, static_cast<int>(m_overlapCandidates.size()));
            update();
        }
    }
}

void ScreenCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    m_lastCursorWidgetPos = event->position();
    const QPoint dp = m_mapper.widgetToDevice(event->position());
    m_cursorInside = (dp.x() >= 0);
    m_lastDevicePos = dp;
    emit cursorDevicePosChanged(dp, m_cursorInside);

    if (m_mode == CanvasMode::Interact) {
        if (m_mouseDownInInteract) {
            const QSize vid = !m_mapper.videoSize().isEmpty() ? m_mapper.videoSize() : m_mapper.effectiveDeviceSize();
            const QPoint vp = m_mapper.widgetToVideo(event->position());
            if (vp.x() >= 0 && !vid.isEmpty()) {
                emit pointerMoved(vp, vid);
            }
        }
        return;
    }

    if (m_cursorInside) {
        samplePixelAt(dp);
        if (m_arena) {
            const uint32_t hit = m_arena->hitTest(dp);
            if (hit != m_hoveredNode) {
                m_hoveredNode = hit;
            }
        }
    } else {
        m_hoveredNode = kInvalidNode;
    }
    update();
}

void ScreenCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_mouseDownInInteract) {
        m_mouseDownInInteract = false;
        const QSize vid = !m_mapper.videoSize().isEmpty() ? m_mapper.videoSize() : m_mapper.effectiveDeviceSize();
        const QPoint vp = m_mapper.widgetToVideo(event->position());
        if (vp.x() >= 0 && !vid.isEmpty()) {
            emit pointerReleased(vp, vid);
        }
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ScreenCanvasWidget::wheelEvent(QWheelEvent* event) {
    // Option+Wheel cycles overlapping nodes in Inspect/Measure modes
    if ((event->modifiers() & Qt::AltModifier) && m_mode != CanvasMode::Interact) {
        const int dy = event->angleDelta().y();
        if (dy != 0) {
            cycleOverlap(dy > 0 ? -1 : 1);
            event->accept();
            return;
        }
    }

    if (m_mode == CanvasMode::Interact) {
        const QSize vid = !m_mapper.videoSize().isEmpty() ? m_mapper.videoSize() : m_mapper.effectiveDeviceSize();
        const QPoint vp = m_mapper.widgetToVideo(event->position());
        if (vp.x() >= 0 && !vid.isEmpty()) {
            const double h = std::clamp(event->angleDelta().x() / 120.0 * 0.25, -1.0, 1.0);
            const double v = std::clamp(event->angleDelta().y() / 120.0 * 0.25, -1.0, 1.0);
            if (std::abs(h) > 1e-4 || std::abs(v) > 1e-4) {
                emit wheelScrolled(vp, vid, h, v);
                event->accept();
                return;
            }
        }
    }
    QWidget::wheelEvent(event);
}

int ScreenCanvasWidget::mapQtKeyToAndroidKeyCode(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Backspace: return 67;
    case Qt::Key_Delete:    return 112;
    case Qt::Key_Return:
    case Qt::Key_Enter:     return 66;
    case Qt::Key_Escape:    return 4;
    case Qt::Key_Tab:       return 61;
    case Qt::Key_Up:        return 19;
    case Qt::Key_Down:      return 20;
    case Qt::Key_Left:      return 21;
    case Qt::Key_Right:     return 22;
    case Qt::Key_Home:      return 122;
    case Qt::Key_End:       return 123;
    default:                return 0;
    }
}

void ScreenCanvasWidget::keyPressEvent(QKeyEvent* event) {
    if (m_mode != CanvasMode::Interact) {
        if (event->key() == Qt::Key_Tab) {
            cycleOverlap(1);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Backtab) {
            cycleOverlap(-1);
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
        return;
    }

    if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
        QWidget::keyPressEvent(event);
        return;
    }

    const int kc = mapQtKeyToAndroidKeyCode(event->key());
    if (kc != 0) {
        emit keyPressed(kc, event->key());
        event->accept();
        return;
    }

    const QString txt = event->text();
    if (!txt.isEmpty() && txt.at(0).isPrint()) {
        emit textCommitted(txt);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ScreenCanvasWidget::inputMethodEvent(QInputMethodEvent* event) {
    if (m_mode == CanvasMode::Interact && !event->commitString().isEmpty()) {
        emit textCommitted(event->commitString());
        event->accept();
        return;
    }
    QWidget::inputMethodEvent(event);
}

QVariant ScreenCanvasWidget::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImEnabled) {
        return m_mode == CanvasMode::Interact;
    }
    return QWidget::inputMethodQuery(query);
}

void ScreenCanvasWidget::contextMenuEvent(QContextMenuEvent* event) {
    if (!m_arena) return;
    const QPoint dp = m_mapper.widgetToDevice(event->pos());
    if (dp.x() < 0) return;

    // Keep currently selected overlapped node if right-click lands inside it
    uint32_t targetId = m_selectedNode;
    const UiNode* sel = m_arena->node(m_selectedNode);
    if (!sel || !sel->bounds.contains(dp)) {
        m_overlapCandidates = m_arena->hitTestAll(dp);
        if (!m_overlapCandidates.isEmpty()) {
            m_overlapIndex = 0;
            targetId = m_overlapCandidates.first();
            m_selectedNode = targetId;
            emit nodeSelected(targetId, 0, static_cast<int>(m_overlapCandidates.size()));
            update();
        } else {
            targetId = kInvalidNode;
        }
    }

    if (targetId != kInvalidNode) {
        emit nodeContextMenuRequested(targetId, event->globalPos());
    }
}

void ScreenCanvasWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            const QString p = url.toLocalFile().toLower();
            if (p.endsWith(QStringLiteral(".apk")) || p.endsWith(QStringLiteral(".hap")) ||
                p.endsWith(QStringLiteral(".hsp")) || p.endsWith(QStringLiteral(".ipa")) ||
                p.endsWith(QStringLiteral(".app"))) {
                event->acceptProposedAction();
                return;
            }
        }
    }
}

void ScreenCanvasWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        const QString p = url.toLocalFile();
        if (!p.isEmpty()) {
            emit packageFileDropped(p);
            event->acceptProposedAction();
            return;
        }
    }
}

void ScreenCanvasWidget::leaveEvent(QEvent* event) {
    m_cursorInside = false;
    m_hoveredNode = kInvalidNode;
    emit cursorDevicePosChanged(QPoint(-1, -1), false);
    update();
    QWidget::leaveEvent(event);
}

void ScreenCanvasWidget::drawRulers(QPainter& p, const QRectF& disp) {
    const QSize dev = m_mapper.effectiveDeviceSize();
    if (dev.isEmpty() || disp.isEmpty()) return;

    const auto& c = ThemeManager::instance().colors();
    QPen pen(c.textSecondary);
    pen.setWidthF(1.0);
    p.setPen(pen);
    QFont f = font();
    f.setPixelSize(9);
    p.setFont(f);

    const double totalWUnit = m_mapper.pxToDp(dev.width());
    const double totalHUnit = m_mapper.pxToDp(dev.height());
    const int step = totalWUnit > 600 ? 100 : 50;

    for (int u = 0; u <= static_cast<int>(totalWUnit); u += step) {
        const double x = disp.left() + (u / totalWUnit) * disp.width();
        p.drawLine(QPointF(x, disp.top() - 4), QPointF(x, disp.top() - 1));
        if (u > 0 && u % (step * 2) == 0) {
            p.drawText(QRectF(x - 16, disp.top() - 12, 32, 10), Qt::AlignCenter, QString::number(u));
        }
    }
    for (int u = 0; u <= static_cast<int>(totalHUnit); u += step) {
        const double y = disp.top() + (u / totalHUnit) * disp.height();
        p.drawLine(QPointF(disp.left() - 4, y), QPointF(disp.left() - 1, y));
    }
}

void ScreenCanvasWidget::drawAllBoundsWireframe(QPainter& p) {
    if (!m_arena) return;
    QPen containerPen(QColor(0, 210, 255, 160), 1.0, Qt::DashLine);
    QPen leafPen(QColor(255, 55, 180, 175), 1.0, Qt::SolidLine);
    p.setBrush(Qt::NoBrush);

    for (const UiNode& n : m_arena->nodes()) {
        if (!n.isVisible() || n.bounds.isEmpty()) continue;
        const QRectF r = m_mapper.deviceToWidget(n.bounds);
        if (r.width() < 2.0 || r.height() < 2.0) continue;
        p.setPen(n.childCount > 0 ? containerPen : leafPen);
        p.drawRect(r);
    }
}

void ScreenCanvasWidget::drawMeasureOverlay(QPainter& p, const UiNode& base, const UiNode& target) {
    const QRectF rA = m_mapper.deviceToWidget(base.bounds);
    const QRectF rB = m_mapper.deviceToWidget(target.bounds);
    if (rA.isEmpty() || rB.isEmpty()) return;

    const QColor red(QStringLiteral("#FF3B30"));
    p.setPen(QPen(red, 1.5));
    p.setBrush(QColor(255, 59, 48, 28));
    p.drawRect(rB);

    auto drawRedline = [&](const QPointF& p1, const QPointF& p2, int distPx, bool horizontal) {
        if (distPx <= 0) return;
        p.setPen(QPen(red, 1.5));
        p.drawLine(p1, p2);
        if (horizontal) {
            p.drawLine(QPointF(p1.x(), p1.y() - 4), QPointF(p1.x(), p1.y() + 4));
            p.drawLine(QPointF(p2.x(), p2.y() - 4), QPointF(p2.x(), p2.y() + 4));
        } else {
            p.drawLine(QPointF(p1.x() - 4, p1.y()), QPointF(p1.x() + 4, p1.y()));
            p.drawLine(QPointF(p2.x() - 4, p2.y()), QPointF(p2.x() + 4, p2.y()));
        }

        const QString label = QStringLiteral("%1%2 (%3px)")
                                  .arg(m_mapper.pxToDpRounded(distPx))
                                  .arg(m_densityUnit)
                                  .arg(distPx);
        QFont f = font();
        f.setPixelSize(10);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const QSize ts = QFontMetrics(f).size(Qt::TextSingleLine, label);
        const QPointF mid = (p1 + p2) * 0.5;
        QRectF pill(mid.x() - ts.width() * 0.5 - 5, mid.y() - ts.height() * 0.5 - 2,
                    ts.width() + 10, ts.height() + 4);
        p.setPen(Qt::NoPen);
        p.setBrush(red);
        p.drawRoundedRect(pill, 4, 4);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, label);
    };

    const QRect& bA = base.bounds;
    const QRect& bB = target.bounds;

    // Horizontal gap or inner margin
    const double midY = std::clamp((std::max(rA.top(), rB.top()) + std::min(rA.bottom(), rB.bottom())) * 0.5,
                                   rA.top(), rA.bottom());
    if (bB.left() > bA.right()) {
        drawRedline(QPointF(rA.right(), midY), QPointF(rB.left(), midY), bB.left() - (bA.right() + 1), true);
    } else if (bA.left() > bB.right()) {
        drawRedline(QPointF(rB.right(), midY), QPointF(rA.left(), midY), bA.left() - (bB.right() + 1), true);
    } else {
        const int leftDiff = std::abs(bA.left() - bB.left());
        if (leftDiff > 0) {
            drawRedline(QPointF(std::min(rA.left(), rB.left()), midY),
                        QPointF(std::max(rA.left(), rB.left()), midY), leftDiff, true);
        }
    }

    // Vertical gap or inner margin
    const double midX = std::clamp((std::max(rA.left(), rB.left()) + std::min(rA.right(), rB.right())) * 0.5,
                                   rA.left(), rA.right());
    if (bB.top() > bA.bottom()) {
        drawRedline(QPointF(midX, rA.bottom()), QPointF(midX, rB.top()), bB.top() - (bA.bottom() + 1), false);
    } else if (bA.top() > bB.bottom()) {
        drawRedline(QPointF(midX, rB.bottom()), QPointF(midX, rA.top()), bA.top() - (bB.bottom() + 1), false);
    } else {
        const int topDiff = std::abs(bA.top() - bB.top());
        if (topDiff > 0) {
            drawRedline(QPointF(midX, std::min(rA.top(), rB.top())),
                        QPointF(midX, std::max(rA.top(), rB.top())), topDiff, false);
        }
    }
}

void ScreenCanvasWidget::drawInspectTooltip(QPainter& p, const QPointF& cursorPos, const UiNode& node) {
    const auto& c = ThemeManager::instance().colors();
    QString line1 = node.shortClass.isEmpty() ? node.className : node.shortClass;
    if (!node.shortId.isEmpty()) line1 += QStringLiteral(" #") + node.shortId;
    const QString line2 = QStringLiteral("%1×%2 %3 · %4")
                              .arg(m_mapper.pxToDpRounded(node.bounds.width()))
                              .arg(m_mapper.pxToDpRounded(node.bounds.height()))
                              .arg(m_densityUnit)
                              .arg(m_lastSampledColor.isValid() ? m_lastSampledColor.name().toUpper() : QStringLiteral("—"));

    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    const QFontMetrics fm(f);
    const int boxW = std::max(fm.horizontalAdvance(line1), fm.horizontalAdvance(line2) + 16) + 16;
    const int boxH = 38;

    double tx = cursorPos.x() + 14;
    double ty = cursorPos.y() + 14;
    if (tx + boxW > width() - 6) tx = cursorPos.x() - boxW - 10;
    if (ty + boxH > height() - 6) ty = cursorPos.y() - boxH - 10;
    tx = std::max(6.0, tx);
    ty = std::max(6.0, ty);

    QRectF tipRect(tx, ty, boxW, boxH);
    p.setPen(QPen(c.hairline, 1));
    p.setBrush(QColor(24, 24, 27, 232));
    p.drawRoundedRect(tipRect, 6, 6);

    p.setPen(QColor(QStringLiteral("#F5F5F7")));
    p.drawText(QRectF(tx + 8, ty + 4, boxW - 16, 15), Qt::AlignVCenter | Qt::AlignLeft, line1);

    int line2X = static_cast<int>(tx + 8);
    if (m_lastSampledColor.isValid()) {
        p.setPen(QPen(Qt::white, 0.8));
        p.setBrush(m_lastSampledColor);
        p.drawRoundedRect(QRectF(line2X, ty + 22, 10, 10), 2, 2);
        line2X += 14;
    }
    p.setPen(QColor(QStringLiteral("#AEAEB2")));
    p.drawText(QRectF(line2X, ty + 20, boxW - (line2X - tx) - 6, 14), Qt::AlignVCenter | Qt::AlignLeft, line2);
}

void ScreenCanvasWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const auto& c = ThemeManager::instance().colors();
    const bool dark = ThemeManager::instance().isDark();
    p.fillRect(rect(), c.canvasBg);

    // Subtle architectural dot-grid studio backdrop
    QColor dotCol = dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 22);
    p.setPen(Qt::NoPen);
    p.setBrush(dotCol);
    constexpr int step = 18;
    for (int y = step / 2; y < height(); y += step) {
        for (int x = step / 2; x < width(); x += step) {
            p.drawRect(x, y, 1, 1);
        }
    }

    const QRectF disp = m_mapper.displayRect();
    if (m_frame.isNull() || disp.isEmpty()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal cw = std::min<qreal>(300.0, width() - 40.0);
        const qreal ch = 152.0;
        const QRectF card((width() - cw) * 0.5, (height() - ch) * 0.5, cw, ch);

        p.setPen(QPen(c.hairline, 1.0));
        p.setBrush(c.surfaceBg);
        p.drawRoundedRect(card, 14, 14);

        // Minimal phone vector outline
        const QRectF phone(card.center().x() - 16, card.top() + 24, 32, 54);
        p.setPen(QPen(c.accent, 1.8));
        p.setBrush(c.accentSoft);
        p.drawRoundedRect(phone, 6, 6);
        p.drawLine(QPointF(phone.center().x() - 5, phone.bottom() - 6),
                   QPointF(phone.center().x() + 5, phone.bottom() - 6));

        QFont tf = font();
        tf.setPixelSize(13);
        tf.setWeight(QFont::DemiBold);
        p.setFont(tf);
        p.setPen(c.textPrimary);
        p.drawText(QRectF(card.left() + 16, phone.bottom() + 14, card.width() - 32, 22),
                   Qt::AlignCenter, m_placeholder);

        QFont sf = font();
        sf.setPixelSize(11);
        p.setFont(sf);
        p.setPen(c.textSecondary);
        p.drawText(QRectF(card.left() + 16, phone.bottom() + 36, card.width() - 32, 20),
                   Qt::AlignCenter, QStringLiteral("支持 Android · HarmonyOS NEXT · iOS"));
        return;
    }

    // Soft studio drop shadow behind mirrored device screen
    p.setRenderHint(QPainter::Antialiasing, true);
    for (int i = 4; i >= 1; --i) {
        QColor shadow(0, 0, 0, dark ? (14 * (5 - i)) : (7 * (5 - i)));
        p.setPen(Qt::NoPen);
        p.setBrush(shadow);
        p.drawRoundedRect(disp.adjusted(-i * 1.5, -i + 2, i * 1.5, i * 2 + 2), 10, 10);
    }

    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(disp, m_frame);

    p.setRenderHint(QPainter::Antialiasing, true);
    if (m_showRulers) {
        drawRulers(p, disp);
    }

    if (m_showAllBounds && m_arena) {
        drawAllBoundsWireframe(p);
    }

    if (m_arena && m_mode != CanvasMode::Interact) {
        // Selected node: accent blue solid frame
        if (const UiNode* sel = m_arena->node(m_selectedNode)) {
            if (!sel->bounds.isEmpty()) {
                const QRectF r = m_mapper.deviceToWidget(sel->bounds);
                p.setPen(QPen(c.accent, 2.0));
                p.setBrush(c.accentSoft);
                p.drawRect(r);
            }
        }

        // Hovered node
        if (const UiNode* hov = m_arena->node(m_hoveredNode)) {
            if (!hov->bounds.isEmpty()) {
                if (m_mode == CanvasMode::Measure && m_selectedNode != kInvalidNode &&
                    m_selectedNode != m_hoveredNode) {
                    if (const UiNode* base = m_arena->node(m_selectedNode)) {
                        drawMeasureOverlay(p, *base, *hov);
                    }
                } else {
                    const QRectF r = m_mapper.deviceToWidget(hov->bounds);
                    p.setPen(QPen(QColor(QStringLiteral("#FF9F0A")), 1.5, Qt::DashLine));
                    p.setBrush(QColor(255, 159, 10, 22));
                    p.drawRect(r);
                    if (m_cursorInside) {
                        drawInspectTooltip(p, m_lastCursorWidgetPos, *hov);
                    }
                }
            }
        }
    }

    // Frozen badge pill in top-right corner
    if (m_frozen) {
        QRectF pill(disp.right() - 78, disp.top() + 8, 70, 22);
        p.setPen(Qt::NoPen);
        p.setBrush(c.accent);
        p.drawRoundedRect(pill, 11, 11);
        p.setPen(Qt::white);
        QFont f = font();
        f.setPixelSize(11);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("已冻结"));
    }
}

} // namespace dl
