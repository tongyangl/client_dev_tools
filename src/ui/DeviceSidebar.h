#pragma once

#include "core/DeviceInfo.h"

#include <QAbstractButton>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace dl {

class DeviceCardButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit DeviceCardButton(const DeviceInfo& info, QWidget* parent = nullptr);

    void setDeviceInfo(const DeviceInfo& info);
    const DeviceInfo& deviceInfo() const { return m_info; }

    QSize sizeHint() const override { return QSize(160, 48); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    DeviceInfo m_info;
    bool m_hovered = false;
};

class DeviceSidebar : public QWidget {
    Q_OBJECT
public:
    explicit DeviceSidebar(QWidget* parent = nullptr);

    void setDevices(const QVector<DeviceInfo>& devices, const QString& activeUniqueKey);
    void setActiveDevice(const DeviceInfo& info);
    void setEngineOptions(const QVector<InspectorEngineOption>& options, const QString& selectedId);
    void setActiveDrawerTab(int tabIndex, bool drawerOpen);
    void setEnvironmentWarning(bool hasWarning);

signals:
    void deviceSelected(const QString& uniqueKey);
    void engineChanged(const QString& engineId);
    void drawerTabRequested(int tabIndex);
    void themeCycleRequested();
    void envCheckRequested();

private:
    void refreshThemeIcons();

    QScrollArea* m_cardsScroll = nullptr;
    QWidget* m_cardsContainer = nullptr;
    QVBoxLayout* m_cardsLayout = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QVector<DeviceCardButton*> m_cards;

    QVector<QPushButton*> m_toolBtns;
    QComboBox* m_engineCombo = nullptr;
    QLabel* m_metricsLabel = nullptr;
    QPushButton* m_themeBtn = nullptr;
    QPushButton* m_envBtn = nullptr;
    bool m_envHasWarning = false;
};

} // namespace dl
