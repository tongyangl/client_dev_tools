#pragma once

#include <QColor>
#include <QIcon>

namespace dl {

enum class IconId {
    SidebarLeft,
    TreePanel,
    InspectorPanel,
    ChevronLeft,
    ChevronRight,
    Refresh,
    Cursor,
    Crosshair,
    Ruler,
    Snowflake,
    GridBounds,
    Terminal,
    Layers,
    Sliders,
    Package,
    Link,
    Back,
    Home,
    Recents,
    Camera,
    Stop,
    Trash,
    Clipboard,
    Sync,
    Send,
    Copy,
    Eyedropper,
    Sun,
    Moon,
    Settings,
    Warning,
};

class IconFactory {
public:
    static QIcon make(IconId id, const QColor& color, int size = 16);
    static QIcon makeThemed(IconId id, int size = 16);
    static QIcon makeToggle(IconId id, const QColor& normalColor, const QColor& activeColor, int size = 16);
    static QIcon makeDot(const QColor& color, int diameter = 8);
};

} // namespace dl
