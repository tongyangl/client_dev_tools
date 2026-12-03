#include "ui/DeviceSidebar.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace dl {

DeviceCardButton::DeviceCardButton(const DeviceInfo& info, QWidget* parent)
    : QAbstractButton(parent),
      m_info(info) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(48);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void DeviceCardButton::setDeviceInfo(const DeviceInfo& info) {
    m_info = info;
    update();
}

void DeviceCardButton::enterEvent(QEnterEvent* event) {
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void DeviceCardButton::leaveEvent(QEvent* event) {
    m_hovered = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void DeviceCardButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto& c = ThemeManager::instance().colors();
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);

    if (isChecked()) {
        p.setPen(Qt::NoPen);
        p.setBrush(c.accent);
        p.drawRoundedRect(r, 8, 8);
    } else if (m_hovered) {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.hoverBg);
        p.drawRoundedRect(r, 8, 8);
    } else {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.surfaceBg);
        p.drawRoundedRect(r, 8, 8);
    }

    // Status dot color
    QColor dotColor = c.success;
    if (!m_info.isOnline()) {
        dotColor = (m_info.state == QStringLiteral("unauthorized") || m_info.state == QStringLiteral("unpaired"))
                       ? c.warning
                       : c.danger;
    } else if (m_info.platform == DevicePlatform::HarmonyNext) {
        dotColor = QColor(QStringLiteral("#32ADE6"));
    } else if (m_info.platform == DevicePlatform::iOS) {
        dotColor = m_info.isSimulator ? QColor(QStringLiteral("#BF5AF2")) : QColor(QStringLiteral("#64D2FF"));
    }

    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? Qt::white : dotColor);
    p.drawEllipse(QPointF(14, 17), 4, 4);

    QFont titleFont = font();
    titleFont.setPixelSize(12);
    titleFont.setWeight(QFont::DemiBold);
    p.setFont(titleFont);
    p.setPen(isChecked() ? Qt::white : c.textPrimary);
    const QString name = QFontMetrics(titleFont).elidedText(m_info.displayName(), Qt::ElideRight, width() - 32);
    p.drawText(QRectF(24, 6, width() - 30, 20), Qt::AlignVCenter | Qt::AlignLeft, name);

    QFont subFont = font();
    subFont.setPixelSize(10);
    p.setFont(subFont);
    QColor subColor = isChecked() ? QColor(255, 255, 255, 210) : c.textSecondary;
    p.setPen(subColor);
    QString sub = m_info.platformBadge();
    if (!m_info.androidVersion.isEmpty()) {
        sub += QStringLiteral(" ") + m_info.androidVersion;
    }
    if (!m_info.isOnline()) {
        sub += QStringLiteral(" · ") + m_info.state;
    }
    const QString elidedSub = QFontMetrics(subFont).elidedText(sub, Qt::ElideRight, width() - 32);
    p.drawText(QRectF(24, 25, width() - 30, 17), Qt::AlignVCenter | Qt::AlignLeft, elidedSub);
}

DeviceSidebar::DeviceSidebar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("DeviceSidebar"));
    setMinimumWidth(148);
    setMaximumWidth(260);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto* devTitle = new QLabel(QStringLiteral("设备"), this);
    devTitle->setProperty("muted", true);
    QFont secFont = devTitle->font();
    secFont.setPixelSize(11);
    secFont.setWeight(QFont::DemiBold);
    devTitle->setFont(secFont);
    root->addWidget(devTitle);

    m_cardsScroll = new QScrollArea(this);
    m_cardsScroll->setWidgetResizable(true);
    m_cardsScroll->setFrameShape(QFrame::NoFrame);
    m_cardsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_cardsScroll->setMaximumHeight(4 * 54 + 6);

    m_cardsContainer = new QWidget(m_cardsScroll);
    m_cardsLayout = new QVBoxLayout(m_cardsContainer);
    m_cardsLayout->setContentsMargins(0, 0, 0, 0);
    m_cardsLayout->setSpacing(6);

    m_emptyLabel = new QLabel(QStringLiteral("等待设备接入…"), m_cardsContainer);
    m_emptyLabel->setProperty("muted", true);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setFixedHeight(44);
    m_cardsLayout->addWidget(m_emptyLabel);
    m_cardsLayout->addStretch(1);
    m_cardsScroll->setWidget(m_cardsContainer);
    root->addWidget(m_cardsScroll);

    auto* toolTitle = new QLabel(QStringLiteral("调试工具"), this);
    toolTitle->setProperty("muted", true);
    toolTitle->setFont(secFont);
    root->addWidget(toolTitle);

    struct ToolSpec {
        const char* label;
        IconId icon;
        int tabIdx;
    };
    const ToolSpec specs[] = {
        {"实时日志", IconId::Terminal, 0},
        {"页面栈", IconId::Layers, 1},
        {"系统开关", IconId::Sliders, 2},
        {"Schema 跳转", IconId::Link, 3},
        {"运行日志", IconId::Settings, 4},
    };
    for (const auto& s : specs) {
        auto* btn = new QPushButton(QString::fromUtf8(s.label), this);
        btn->setProperty("role", QStringLiteral("sidebarTool"));
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QStringLiteral("text-align: left; padding-left: 8px;"));
        btn->setFixedHeight(28);
        connect(btn, &QPushButton::clicked, this, [this, idx = s.tabIdx]() {
            emit drawerTabRequested(idx);
        });
        m_toolBtns.push_back(btn);
        root->addWidget(btn);
    }

    root->addStretch(1);

    auto* engTitle = new QLabel(QStringLiteral("抓树引擎"), this);
    engTitle->setProperty("muted", true);
    engTitle->setFont(secFont);
    root->addWidget(engTitle);

    m_engineCombo = new QComboBox(this);
    connect(m_engineCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0) {
            emit engineChanged(m_engineCombo->itemData(idx).toString());
        }
    });
    root->addWidget(m_engineCombo);

    m_metricsLabel = new QLabel(QStringLiteral("—"), this);
    m_metricsLabel->setProperty("muted", true);
    m_metricsLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    QFont mf = m_metricsLabel->font();
    mf.setPixelSize(11);
    m_metricsLabel->setFont(mf);
    root->addWidget(m_metricsLabel);

    auto* footer = new QHBoxLayout();
    footer->setSpacing(6);
    m_themeBtn = new QPushButton(QStringLiteral("主题"), this);
    m_themeBtn->setProperty("role", QStringLiteral("sidebarTool"));
    m_themeBtn->setFixedHeight(28);
    connect(m_themeBtn, &QPushButton::clicked, this, &DeviceSidebar::themeCycleRequested);

    m_envBtn = new QPushButton(QStringLiteral("环境"), this);
    m_envBtn->setProperty("role", QStringLiteral("sidebarTool"));
    m_envBtn->setFixedHeight(28);
    connect(m_envBtn, &QPushButton::clicked, this, &DeviceSidebar::envCheckRequested);

    footer->addWidget(m_themeBtn, 1);
    footer->addWidget(m_envBtn, 1);
    root->addLayout(footer);

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() {
        refreshThemeIcons();
    });
    refreshThemeIcons();
}

void DeviceSidebar::setDevices(const QVector<DeviceInfo>& devices, const QString& activeUniqueKey) {
    for (DeviceCardButton* card : m_cards) {
        m_cardsLayout->removeWidget(card);
        card->deleteLater();
    }
    m_cards.clear();

    m_emptyLabel->setVisible(devices.isEmpty());
    for (const DeviceInfo& d : devices) {
        auto* card = new DeviceCardButton(d, m_cardsContainer);
        card->setChecked(d.uniqueKey() == activeUniqueKey);
        const QString key = d.uniqueKey();
        connect(card, &QAbstractButton::clicked, this, [this, key]() {
            emit deviceSelected(key);
        });
        m_cardsLayout->insertWidget(m_cards.size(), card);
        m_cards.push_back(card);
    }

    const int visibleCount = qBound(1, static_cast<int>(devices.size()), 4);
    m_cardsScroll->setFixedHeight(visibleCount * 54 + 4);
}

void DeviceSidebar::setActiveDevice(const DeviceInfo& info) {
    if (info.serial.isEmpty()) {
        m_metricsLabel->setText(QStringLiteral("未选中设备"));
        return;
    }
    const auto cap = info.capabilities();
    if (!m_toolBtns.isEmpty()) {
        m_toolBtns[0]->setText(cap.logToolName);
    }
    const QString sz = info.screenSize.isEmpty()
                           ? QStringLiteral("—")
                           : QStringLiteral("%1×%2").arg(info.screenSize.width()).arg(info.screenSize.height());
    m_metricsLabel->setText(QStringLiteral("%1 · %2x (%3)")
                                .arg(sz)
                                .arg(info.densityScale(), 0, 'f', 2)
                                .arg(cap.densityUnit));
}

void DeviceSidebar::setEngineOptions(const QVector<InspectorEngineOption>& options, const QString& selectedId) {
    m_engineCombo->blockSignals(true);
    m_engineCombo->clear();
    int matchIdx = 0;
    for (int i = 0; i < options.size(); ++i) {
        m_engineCombo->addItem(options[i].label, options[i].id);
        m_engineCombo->setItemData(i, options[i].description, Qt::ToolTipRole);
        if (options[i].id == selectedId) {
            matchIdx = i;
        }
    }
    m_engineCombo->setCurrentIndex(matchIdx);
    m_engineCombo->blockSignals(false);
}

void DeviceSidebar::setActiveDrawerTab(int tabIndex, bool drawerOpen) {
    for (int i = 0; i < m_toolBtns.size(); ++i) {
        m_toolBtns[i]->setChecked(drawerOpen && i == tabIndex);
    }
}

void DeviceSidebar::setEnvironmentWarning(bool hasWarning) {
    m_envHasWarning = hasWarning;
    refreshThemeIcons();
}

void DeviceSidebar::refreshThemeIcons() {
    const auto& c = ThemeManager::instance().colors();
    const IconId icons[] = {IconId::Terminal, IconId::Layers, IconId::Sliders, IconId::Link, IconId::Settings};
    for (int i = 0; i < m_toolBtns.size() && i < 5; ++i) {
        m_toolBtns[i]->setIcon(IconFactory::makeToggle(icons[i], c.textSecondary, c.accent, 14));
    }

    const auto mode = ThemeManager::instance().mode();
    m_themeBtn->setIcon(IconFactory::make(ThemeManager::instance().isDark() ? IconId::Moon : IconId::Sun,
                                          c.textPrimary, 14));
    m_themeBtn->setText(mode == ThemeMode::System ? QStringLiteral("跟随")
                                                  : (mode == ThemeMode::Dark ? QStringLiteral("深色")
                                                                             : QStringLiteral("浅色")));

    if (m_envHasWarning) {
        m_envBtn->setIcon(IconFactory::make(IconId::Warning, c.warning, 14));
    } else {
        m_envBtn->setIcon(IconFactory::make(IconId::Settings, c.textSecondary, 14));
    }
}

} // namespace dl
