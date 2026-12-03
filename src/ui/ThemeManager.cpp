#include "ui/ThemeManager.h"

#include "core/AppConfig.h"
#include "ui/MacWindowChrome.h"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>

namespace dl {

ThemeManager& ThemeManager::instance() {
    static ThemeManager s_inst;
    return s_inst;
}

ThemeManager::ThemeManager(QObject* parent) : QObject(parent) {}

QString ThemeManager::modeToString(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Dark:   return QStringLiteral("dark");
    case ThemeMode::Light:  return QStringLiteral("light");
    case ThemeMode::System: return QStringLiteral("system");
    }
    return QStringLiteral("system");
}

ThemeMode ThemeManager::modeFromString(const QString& str) {
    const QString s = str.trimmed().toLower();
    if (s == QStringLiteral("dark")) return ThemeMode::Dark;
    if (s == QStringLiteral("light")) return ThemeMode::Light;
    return ThemeMode::System;
}

void ThemeManager::initialize() {
    if (m_initialized) return;
    m_initialized = true;

    if (auto* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
        qApp->setStyle(fusion);
    }

    m_mode = modeFromString(AppConfig::instance().themeMode());

    if (auto* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
            if (m_mode == ThemeMode::System) {
                applyEffectiveTheme();
            }
        });
    }

    applyEffectiveTheme();
}

void ThemeManager::setMode(ThemeMode mode) {
    if (m_mode == mode && m_initialized) return;
    m_mode = mode;
    AppConfig::instance().setThemeMode(modeToString(mode));
    applyEffectiveTheme();
}

void ThemeManager::cycleMode() {
    switch (m_mode) {
    case ThemeMode::System: setMode(ThemeMode::Dark); break;
    case ThemeMode::Dark:   setMode(ThemeMode::Light); break;
    case ThemeMode::Light:  setMode(ThemeMode::System); break;
    }
}

bool ThemeManager::detectSystemDark() const {
    if (auto* hints = QGuiApplication::styleHints()) {
        return hints->colorScheme() == Qt::ColorScheme::Dark;
    }
    return true;
}

void ThemeManager::applyEffectiveTheme() {
    if (m_mode == ThemeMode::System) {
        m_effectiveDark = detectSystemDark();
        applyMacApplicationAppearance(MacAppearanceMode::System);
    } else if (m_mode == ThemeMode::Dark) {
        m_effectiveDark = true;
        applyMacApplicationAppearance(MacAppearanceMode::Dark);
    } else {
        m_effectiveDark = false;
        applyMacApplicationAppearance(MacAppearanceMode::Light);
    }

    if (m_effectiveDark) {
        m_colors.windowBg      = QColor(QStringLiteral("#1C1C1F"));
        m_colors.sidebarBg     = QColor(QStringLiteral("#18181B"));
        m_colors.surfaceBg     = QColor(QStringLiteral("#232326"));
        m_colors.canvasBg      = QColor(QStringLiteral("#121214"));
        m_colors.accent        = QColor(QStringLiteral("#0A84FF"));
        m_colors.accentSoft    = QColor(10, 132, 255, 42);
        m_colors.textPrimary   = QColor(QStringLiteral("#F5F5F7"));
        m_colors.textSecondary = QColor(QStringLiteral("#98989D"));
        m_colors.danger        = QColor(QStringLiteral("#FF453A"));
        m_colors.warning       = QColor(QStringLiteral("#FF9F0A"));
        m_colors.success       = QColor(QStringLiteral("#30D158"));
        m_colors.hairline      = QColor(255, 255, 255, 24);
        m_colors.hoverBg       = QColor(255, 255, 255, 18);
    } else {
        m_colors.windowBg      = QColor(QStringLiteral("#F5F5F7"));
        m_colors.sidebarBg     = QColor(QStringLiteral("#F2F2F7"));
        m_colors.surfaceBg     = QColor(QStringLiteral("#FFFFFF"));
        m_colors.canvasBg      = QColor(QStringLiteral("#EAEAEF"));
        m_colors.accent        = QColor(QStringLiteral("#007AFF"));
        m_colors.accentSoft    = QColor(0, 122, 255, 32);
        m_colors.textPrimary   = QColor(QStringLiteral("#1D1D1F"));
        m_colors.textSecondary = QColor(QStringLiteral("#6E6E73"));
        m_colors.danger        = QColor(QStringLiteral("#FF3B30"));
        m_colors.warning       = QColor(QStringLiteral("#FF9500"));
        m_colors.success       = QColor(QStringLiteral("#34C759"));
        m_colors.hairline      = QColor(0, 0, 0, 23);
        m_colors.hoverBg       = QColor(0, 0, 0, 13);
    }

    QPalette pal;
    pal.setColor(QPalette::Window, m_colors.windowBg);
    pal.setColor(QPalette::WindowText, m_colors.textPrimary);
    pal.setColor(QPalette::Base, m_colors.surfaceBg);
    pal.setColor(QPalette::AlternateBase, m_colors.sidebarBg);
    pal.setColor(QPalette::Text, m_colors.textPrimary);
    pal.setColor(QPalette::Button, m_colors.surfaceBg);
    pal.setColor(QPalette::ButtonText, m_colors.textPrimary);
    pal.setColor(QPalette::Highlight, m_colors.accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::PlaceholderText, m_colors.textSecondary);
    pal.setColor(QPalette::ToolTipBase, m_colors.surfaceBg);
    pal.setColor(QPalette::ToolTipText, m_colors.textPrimary);
    qApp->setPalette(pal);

    qApp->setStyleSheet(buildStylesheet(m_colors, m_effectiveDark));
    emit themeChanged(m_effectiveDark);
}

QString ThemeManager::buildStylesheet(const ThemeColors& c, bool dark) const {
    const QString hairline = dark ? QStringLiteral("rgba(255,255,255,0.095)")
                                  : QStringLiteral("rgba(0,0,0,0.09)");
    const QString hover = dark ? QStringLiteral("rgba(255,255,255,0.075)")
                               : QStringLiteral("rgba(0,0,0,0.05)");
    const QString accentSoft = dark ? QStringLiteral("rgba(10,132,255,0.18)")
                                    : QStringLiteral("rgba(0,122,255,0.13)");

    return QStringLiteral(R"(
QMainWindow, QDialog { background: %1; color: %5; }
QWidget#UnifiedHeader { background: %1; border-bottom: 1px solid %8; }
QWidget#DeviceSidebar { background: %2; border-right: 1px solid %8; }
QWidget#PanelHeader, QWidget#SpatialContextBar { background: %1; border-bottom: 1px solid %8; }
QWidget#CanvasActionBar, QWidget#ClipboardBar { background: %1; border-top: 1px solid %8; }
QWidget#MinimalFloatDock { background: %3; border: 1px solid %8; border-radius: 10px; }
QSplitter::handle { background: %8; }
QLabel[muted="true"] { color: %6; }

QPushButton {
  background: %3; color: %5; border: 1px solid %8; border-radius: 6px;
  padding: 4px 9px; font-size: 12px;
}
QPushButton:hover { background: %9; }
QPushButton:disabled { opacity: 0.45; }
QPushButton[role="accentSolid"] { background: %4; color: #FFFFFF; border-color: %4; font-weight: 600; }
QPushButton[role="accentSoft"] { background: %10; color: %4; border-color: transparent; }
QPushButton[role="danger"] { color: %7; border-color: %8; }
QPushButton[role="segBtn"] { background: transparent; border: none; border-radius: 5px; padding: 4px 10px; }
QPushButton[role="segBtn"]:checked { background: %4; color: #FFFFFF; font-weight: 600; }
QPushButton[role="iconToggle"], QPushButton[role="canvasIconBtn"], QPushButton[role="sidebarTool"] {
  background: transparent; border: 1px solid transparent; border-radius: 6px; padding: 4px 6px;
}
QPushButton[role="iconToggle"]:hover, QPushButton[role="canvasIconBtn"]:hover, QPushButton[role="sidebarTool"]:hover { background: %9; }
QPushButton[role="iconToggle"]:checked, QPushButton[role="sidebarTool"]:checked { background: %10; color: %4; }
QPushButton[role="edgeReveal"] { background: %3; border: 1px solid %8; border-radius: 4px; padding: 0px; }
QPushButton[role="chip"] { background: transparent; border: 1px solid %8; border-radius: 10px; padding: 2px 7px; font-size: 11px; }
QPushButton[role="chip"]:checked { background: %10; color: %4; border-color: %4; }

QLineEdit, QPlainTextEdit, QTextEdit, QComboBox, QSpinBox, QDoubleSpinBox {
  background: %3; color: %5; border: 1px solid %8; border-radius: 6px; padding: 3px 7px; font-size: 12px;
}
QLineEdit:focus, QComboBox:focus { border-color: %4; }
QComboBox::drop-down { border: none; width: 18px; }
QComboBox QAbstractItemView {
  background: %3; color: %5; border: 1px solid %8; selection-background-color: %4; selection-color: #FFFFFF; outline: 0;
}
QComboBox QAbstractItemView::item { padding: 4px 8px; color: %5; background: %3; }
QComboBox QAbstractItemView::item:hover { background: %9; color: %5; }
QComboBox QAbstractItemView::item:selected { background: %4; color: #FFFFFF; }

QTreeView, QTableWidget, QListView {
  background: transparent; color: %5; border: none; outline: 0; font-size: 12px;
}
QHeaderView::section {
  background: %1; color: %6; border: none; border-bottom: 1px solid %8; padding: 4px 6px; font-size: 11px;
}
QTabWidget::pane { border: none; background: %1; }
QTabBar::tab {
  background: transparent; color: %6; padding: 5px 12px; border-bottom: 2px solid transparent; font-size: 12px;
}
QTabBar::tab:selected { color: %4; border-bottom-color: %4; font-weight: 600; }
QScrollBar:vertical { width: 7px; background: transparent; }
QScrollBar::handle:vertical { background: %8; border-radius: 3px; min-height: 24px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }
)")
        .arg(c.windowBg.name(), c.sidebarBg.name(), c.surfaceBg.name(), c.accent.name(),
             c.textPrimary.name(), c.textSecondary.name(), c.danger.name(), hairline, hover, accentSoft);
}

} // namespace dl
