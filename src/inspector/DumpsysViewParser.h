#pragma once

#include "inspector/ViewTreeArena.h"

#include <QString>

namespace dl {

class DumpsysViewParser {
public:
    static bool parse(const QString& dumpsysTopOutput,
                      const QString& preferredPackage,
                      ViewTreeArena& arena,
                      QString* errorOut = nullptr);
};

} // namespace dl
