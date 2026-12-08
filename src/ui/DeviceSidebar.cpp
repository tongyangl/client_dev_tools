#include "ui/DeviceSidebar.h"

#include "ui/IconFactory.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QFrame>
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
    setFixedHeight(52);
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
        p.drawRoundedRect(r, 10, 10);
    } else if (m_hovered) {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.hoverBg);
        p.drawRoundedRect(r, 10, 10);
    } else {
        p.setPen(QPen(c.hairline, 1));
        p.setBrush(c.surfaceBg);
        p.drawRoundedRect(r, 10, 10);
    }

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

    // Left subtle phone icon glyph
    const QColor iconCol = isChecked() ? QColor(255, 255, 255, 225) : c.textSecondary;
    p.setPen(QPen(iconCol, 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(11, 16, 11, 20), 2.5, 2.5);
    p.drawLine(QPointF(15, 33), QPointF(18, 33));

    QFont titleFont = font();
    titleFont.setPixelSize(12);
    titleFont.setWeight(QFont::DemiBold);
    p.setFont(titleFont);
    p.setPen(isChecked() ? Qt::white : c.textPrimary);
    const QString name = QFontMetrics(titleFont).elidedText(m_info.displayName(), Qt::ElideRight, width() - 50);
    p.drawText(QRectF(30, 8, width() - 48, 19), Qt::AlignVCenter | Qt::AlignLeft, name);

    QFont subFont = font();
    subFont.setPixelSize(10);
    p.setFont(subFont);
    p.setPen(isChecked() ? QColor(255, 255, 255, 210) : c.textSecondary);
    QString sub = m_info.platformBadge();
    if (!m_info.androidVersion.isEmpty()) {
        sub += QStringLiteral(" ") + m_info.androidVersion;
    }
    if (!m_info.isOnline()) {
        sub += QStringLiteral(" · ") + m_info.state;
    }
    const QString elidedSub = QFontMetrics(subFont).elidedText(sub, Qt::ElideRight, width() - 50);
    p.drawText(QRectF(30, 27, width() - 48, 16), Qt::AlignVCenter | Qt::AlignLeft, elidedSub);

    // Status dot on right
    p.setPen(Qt::NoPen);
    p.setBrush(isChecked() ? QColor(QStringLiteral("#5CFF8D")) : dotColor);
    p.drawEllipse(QPointF(width() - 14, height() * 0.5), 4.0, 4.0);
}

DeviceSidebar::DeviceSidebar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("DeviceSidebar"));
    setMinimumWidth(164);
    setMaximumWidth(260);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 12, 10, 10);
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
    m_cardsScroll->setMaximumHeight(4 * 58 + 6);

    m_cardsContainer = new QWidget(m_cardsScroll);
    m_cardsLayout = new QVBoxLayout(m_cardsContainer);
    m_cardsLayout->setContentsMargins(0, 0, 0, 0);
    m_cardsLayout->setSpacing(6);

    m_emptyLabel = new QLabel(QStringLiteral("等待设备接入…\nUSB / 模拟器自动发现"), m_cardsContainer);
    m_emptyLabel->setProperty("muted", true);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setFixedHeight(58);
    m_emptyLabel->setStyleSheet(QStringLiteral(
        "border: 1px dashed rgba(128,128,140,0.35); border-radius: 10px; font-size: 11px; padding: 6px;"));
    m_cardsLayout->addWidget(m_emptyLabel);
    m_cardsLayout->addStretch(1);
    m_cardsScroll->setWidget(m_cardsContainer);
    root->addWidget(m_cardsScroll);

    root->addSpacing(4);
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
        btn->setStyleSheet(QStringLiteral("text-align: left; padding-left: 9px;"));
        btn->setFixedHeight(30);
        connect(btn, &QPushButton::clicked, this, [this, idx = s.tabIdx]() {
            emit drawerTabRequested(idx);
        });
        m_toolBtns.push_back(btn);
        root->addWidget(btn);
    }

    root->addStretch(1);

    // Compact bottom card
    auto* footerCard = new QFrame(this);
    footerCard->setProperty("card", true);
    auto* fcl = new QVBoxLayout(footerCard);
    fcl->setContentsMargins(8, 8, 8, 8);
    fcl->setSpacing(6);

    auto* engTitle = new QLabel(QStringLiteral("抓树引擎"), footerCard);
    engTitle->setProperty("muted", true);
    QFont ef = engTitle->font();
    ef.setPixelSize(10);
    ef.setWeight(QFont::DemiBold);
    engTitle->setFont(ef);
    fcl->addWidget(engTitle);

    m_engineCombo = new QComboBox(footerCard);
    connect(m_engineCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0) {
            emit engineChanged(m_engineCombo->itemData(idx).toString());
        }
    });
    fcl->addWidget(m_engineCombo);

    m_metricsLabel = new QLabel(QStringLiteral("未选中设备"), footerCard);
    m_metricsLabel->setProperty("muted", true);
    m_metricsLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    QFont mf = m_metricsLabel->font();
    mf.setPixelSize(10);
    m_metricsLabel->setFont(mf);
    fcl->addWidget(m_metricsLabel);

    auto* footer = new QHBoxLayout();
    footer->setSpacing(6);
    m_themeBtn = new QPushButton(QStringLiteral("主题"), footerCard);
    m_themeBtn->setFixedHeight(26);
    connect(m_themeBtn, &QPushButton::clicked, this, &DeviceSidebar::themeCycleRequested);

    m_envBtn = new QPushButton(QStringLiteral("环境"), footerCard);
    m_envBtn->setFixedHeight(26);
    connect(m_envBtn, &QPushButton::clicked, this, &DeviceSidebar::envCheckRequested);

    footer->addWidget(m_themeBtn, 1);
    footer->addWidget(m_envBtn, 1);
    fcl->addLayout(footer);
    root->addWidget(footerCard);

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
    m_cardsScroll->setFixedHeight(devices.isEmpty() ? 64 : (visibleCount * 58 + 4));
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
    m_metricsLabel->setText(QStringLiteral("%1 · %2x %3")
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
                                          c.textPrimary, 13));
    m_themeBtn->setText(mode == ThemeMode::System ? QStringLiteral("跟随")
                                                  : (mode == ThemeMode::Dark ? QStringLiteral("深色")
                                                                             : QStringLiteral("浅色")));

    if (m_envHasWarning) {
        m_envBtn->setIcon(IconFactory::make(IconId::Warning, c.warning, 13));
    } else {
        m_envBtn->setIcon(IconFactory::make(IconId::Settings, c.success, 13));
    }
}

} // namespace dl
