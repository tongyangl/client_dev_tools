#pragma once

#include "inspector/ViewTreeArena.h"

#include <QByteArray>
#include <QRect>
#include <QString>

namespace dl {

class UiAutomatorParser {
public:
    static bool parse(const QByteArray& rawXml, ViewTreeArena& arena, QString* errorOut = nullptr);
    static QRect parseBoundsString(const QString& boundsStr);
};

} // namespace dl
