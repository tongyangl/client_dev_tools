#pragma once

#include "inspector/UiNode.h"

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QWidget>

class QLabel;
class QPushButton;

namespace dl {

class BoxModelDiagram : public QWidget {
    Q_OBJECT
public:
    explicit BoxModelDiagram(QWidget* parent = nullptr);

    void setNodeMetrics(const QRect& bounds, const Insets& margin, const Insets& padding,
                        double densityScale, const QString& densityUnit);
    void clear();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_hasNode = false;
    QRect m_bounds;
    Insets m_margin;
    Insets m_padding;
    double m_scale = 2.625;
    QString m_unit = QStringLiteral("dp");
};

class MagnifierSwatch : public QWidget {
    Q_OBJECT
public:
    explicit MagnifierSwatch(QWidget* parent = nullptr);

    void setSample(const QImage& patch3x3, const QColor& centerColor);
    void clear();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage m_patch;
    QColor m_centerColor;
};

class BoxModelWidget : public QWidget {
    Q_OBJECT
public:
    explicit BoxModelWidget(QWidget* parent = nullptr);

    void setNode(const UiNode* node, double densityScale, const QString& densityUnit);
    void setPixelSample(const QPoint& devicePos, const QColor& color, const QImage& patch3x3);
    void clear();

private:
    MagnifierSwatch* m_magnifier = nullptr;
    QLabel* m_colorHexLabel = nullptr;
    QLabel* m_coordLabel = nullptr;
    QPushButton* m_copyColorBtn = nullptr;
    BoxModelDiagram* m_diagram = nullptr;
    QString m_currentHex;
};

} // namespace dl
