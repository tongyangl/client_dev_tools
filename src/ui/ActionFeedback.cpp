#include "ui/ActionFeedback.h"

#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QTimer>

namespace dl {

BusyButton::BusyButton(const QString& text, QWidget* parent)
    : QPushButton(text, parent),
      m_idleText(text),
      m_spinTimer(new QTimer(this)) {
    m_spinTimer->setInterval(80);
    connect(m_spinTimer, &QTimer::timeout, this, [this]() {
        m_angleDeg = (m_angleDeg + 30) % 360;
        update();
    });
}

BusyButton::~BusyButton() {
    m_spinTimer->stop();
}

void BusyButton::setBusy(bool busy, const QString& busyText) {
    if (m_busy == busy) return;
    m_busy = busy;
    if (busy) {
        m_idleText = text();
        m_idleIcon = icon();
        setEnabled(false);
        setIcon(QIcon());
        if (!busyText.isEmpty()) {
            setText(busyText);
        }
        m_angleDeg = 0;
        m_spinTimer->start();
    } else {
        m_spinTimer->stop();
        setText(m_idleText);
        setIcon(m_idleIcon);
        setEnabled(true);
    }
    update();
}

void BusyButton::paintEvent(QPaintEvent* event) {
    QPushButton::paintEvent(event);
    if (!m_busy) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const int d = qMin(14, height() - 10);
    const int x = text().isEmpty() ? (width() - d) / 2 : 8;
    const int y = (height() - d) / 2;
    QRectF arcRect(x, y, d, d);

    QPen trackPen(palette().color(QPalette::ButtonText));
    trackPen.setWidthF(1.8);
    trackPen.setCapStyle(Qt::RoundCap);
    QColor faded = trackPen.color();
    faded.setAlpha(60);
    trackPen.setColor(faded);
    p.setPen(trackPen);
    p.drawEllipse(arcRect);

    QPen spinPen(palette().color(QPalette::Highlight));
    spinPen.setWidthF(1.8);
    spinPen.setCapStyle(Qt::RoundCap);
    p.setPen(spinPen);
    p.drawArc(arcRect, -m_angleDeg * 16, 100 * 16);
}

void showActionError(QWidget* parent, const QString& title, const QString& detail) {
    auto* box = new QMessageBox(QMessageBox::Warning, title, detail, QMessageBox::Ok, parent);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(parent ? Qt::WindowModal : Qt::NonModal);
    box->show();
}

} // namespace dl
