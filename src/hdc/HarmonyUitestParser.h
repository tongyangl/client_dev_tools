#pragma once

#include "inspector/ViewTreeArena.h"

#include <QByteArray>
#include <QRect>
#include <QString>

namespace dl {

class HarmonyUitestParser {
public:
    static bool parseUitestJson(const QByteArray& rawJson, ViewTreeArena& arena, QString* errorOut = nullptr);
    static bool parseHidumperElement(const QString& rawText, ViewTreeArena& arena, QString* errorOut = nullptr);

    static QRect parseBounds(const QString& boundsStr);
    static int extractFocusedWindowId(const QString& windowManagerDump);
};

} // namespace dl
