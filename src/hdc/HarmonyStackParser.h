#pragma once

#include "inspector/ActivityStackParser.h"

#include <QString>

namespace dl {

class HarmonyStackParser {
public:
    static constexpr const char* kSectionAbilities = "===DL_HM_SECTION_ABILITIES===";
    static constexpr const char* kSectionWindows = "===DL_HM_SECTION_WINDOWS===";

    static QString buildCombinedCommand();
    static PageStackSnapshot parseCombinedDump(const QString& rawOutput);
};

} // namespace dl
