#pragma once

class QWidget;

namespace dl {

enum class MacAppearanceMode {
    System = 0,
    Dark = 1,
    Light = 2,
};

void configureMacWindowChrome(QWidget* window, bool darkMode);
void applyMacWindowAppearance(QWidget* window, MacAppearanceMode mode);
void applyMacApplicationAppearance(MacAppearanceMode mode);

} // namespace dl
