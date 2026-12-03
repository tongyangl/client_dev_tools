#pragma once

#include <QColor>
#include <QObject>
#include <QString>

namespace dl {

enum class ThemeMode {
    System = 0,
    Dark = 1,
    Light = 2,
};

struct ThemeColors {
    QColor windowBg;
    QColor sidebarBg;
    QColor surfaceBg;
    QColor canvasBg;
    QColor accent;
    QColor accentSoft;
    QColor textPrimary;
    QColor textSecondary;
    QColor danger;
    QColor warning;
    QColor success;
    QColor hairline;
    QColor hoverBg;
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    static ThemeManager& instance();

    void initialize();

    ThemeMode mode() const { return m_mode; }
    void setMode(ThemeMode mode);
    void cycleMode();

    bool isDark() const { return m_effectiveDark; }
    const ThemeColors& colors() const { return m_colors; }

    static QString modeToString(ThemeMode mode);
    static ThemeMode modeFromString(const QString& str);

signals:
    void themeChanged(bool isDark);

private:
    explicit ThemeManager(QObject* parent = nullptr);

    void applyEffectiveTheme();
    bool detectSystemDark() const;
    QString buildStylesheet(const ThemeColors& c, bool dark) const;

    ThemeMode m_mode = ThemeMode::System;
    bool m_effectiveDark = true;
    ThemeColors m_colors;
    bool m_initialized = false;
};

} // namespace dl
