#pragma once

#include "core/DeviceInfo.h"
#include "inspector/ViewTreeArena.h"

#include <QPoint>
#include <QString>

#include <functional>

class QWidget;

namespace dl {

struct ViewContextMenuCallbacks {
    std::function<void(uint32_t)> selectNode;
    std::function<void(const QString&)> filterByClass;
    std::function<void(uint32_t)> startMeasureFromNode;
    std::function<void(const QPoint&)> tapDeviceCenter;
    std::function<void(uint32_t, bool saveToDisk)> cropScreenshot;
    std::function<void(uint32_t, bool hide)> quickToggleHidden;
    std::function<void(uint32_t, float alpha)> quickSetAlpha;
    std::function<void(const QString&)> showStatus;
};

class ViewContextMenu {
public:
    static void exec(QWidget* parent,
                     const QPoint& globalPos,
                     const DeviceInfo& device,
                     const ViewTreeArena& arena,
                     uint32_t nodeId,
                     const ViewContextMenuCallbacks& cb);
};

} // namespace dl
